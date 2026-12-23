//! K3.a's acceptance through the Rust API: provenance on S2's 20 amsmath equations,
//! determinism across processes, the closed list of TeX rules (FD13) against numbers
//! measured with LaTeX, hardening on the malformed corpus, and S2 section 8's layouts.
//! Every string here was written for Palladion (none comes from the public corpus), but for
//! the two bodies `radicals_are_set_by_rule_11_on_tex_boxes` names.
mod common;
use common::{corpus_tool, crate_dir};
use std::process::Command;

use palladion_typeset::{
    Batch, Content, ErrorKind, LayoutBox, LayoutNode, Leaf, NONE, Outline, Output, Request, TextRequest, typeset_batch,
};

const AMSMATH_20: &str = include_str!("../corpus/amsmath-20.txt");
const MALFORMED: &str = include_str!("../corpus/malformed.jsonl");

fn math(tex: &str) -> Content {
    let b = typeset_batch(&[Request::Math(tex)]);
    match b.results.into_iter().next().unwrap() {
        Ok(Output::Content(c)) => c,
        other => panic!("{tex}: {other:?}"),
    }
}

fn width(tex: &str) -> f32 {
    math(tex).width
}

fn close(a: f32, b: f32, tol: f32) -> bool {
    (a - b).abs() <= tol
}

/// The source text an item is attributed to.
fn source<'a>(tex: &'a str, c: &Content, i: usize) -> &'a str {
    let (s, e) = c.items[i].source;
    &tex[s as usize..e as usize]
}

#[test]
fn provenance_is_complete_on_the_amsmath_equations() {
    let eqs: Vec<&str> = AMSMATH_20.lines().filter(|l| !l.trim().is_empty()).collect();
    assert_eq!(eqs.len(), 20);
    let b = typeset_batch(&eqs.iter().map(|t| Request::Math(t)).collect::<Vec<_>>());
    let mut items = 0;
    for (tex, r) in eqs.iter().zip(&b.results) {
        let Ok(Output::Content(c)) = r else { panic!("{tex}: {r:?}") };
        for (i, it) in c.items.iter().enumerate() {
            assert_ne!(it.node, NONE, "{tex}: item {i} is unattributed");
            let n = &c.syntax[it.node as usize];
            assert_eq!((n.start, n.end), it.source, "{tex}: item {i}");
        }
        items += c.items.len();
        // the tree is pre-order: every parent precedes its children
        for (i, n) in c.syntax.iter().enumerate() {
            assert!(n.parent == NONE && i == 0 || (n.parent as usize) < i, "{tex}: node {i}");
        }
    }
    // S2 counted 321 items on these equations
    assert!((300..=340).contains(&items), "{items} items");
}

#[test]
fn output_is_byte_identical_across_processes() {
    let exe = corpus_tool();
    // math lines, and requests as JSON lines (Tex paragraphs among them)
    for name in ["amsmath-20.txt", "tex-paragraphs.jsonl"] {
        let file = format!("{}/corpus/{name}", crate_dir());
        let run = || {
            let out = Command::new(&exe).args(["canon", file.as_str()]).output().expect("runs");
            assert!(out.status.success(), "{}", String::from_utf8_lossy(&out.stderr));
            out.stdout
        };
        let (a, b) = (run(), run());
        assert!(a.len() > 10_000, "{name}");
        assert!(!String::from_utf8_lossy(&a).contains("\"Err\""), "{name}: a request failed");
        assert!(a == b, "{name}: two processes produced different bytes");
    }
}

#[test]
fn batch_outlines_are_shared_and_complete() {
    let b: Batch = typeset_batch(&[Request::Math("x + x"), Request::Math("x^2")]);
    let glyphs: Vec<_> = b.outlines.iter().filter(|o| o.glyph.is_some()).collect();
    let mut keys: Vec<_> = glyphs.iter().map(|o| (o.glyph, o.font.clone())).collect();
    keys.sort();
    keys.dedup();
    assert_eq!(keys.len(), glyphs.len(), "a glyph appears once in the table");
    for r in &b.results {
        let Ok(Output::Content(c)) = r else { panic!("{r:?}") };
        assert!(c.items.iter().all(|i| (i.outline as usize) < b.outlines.len()));
    }
}

// --- FD13's closed list, against LaTeX (amsmath, 10pt, \displaystyle; measured with
// `latex` and \showthe\wd). Fonts differ slightly (NewCM against CM), so differences
// are compared rather than absolute widths where glyphs dominate.

const THIN: f32 = 1.0 / 6.0;

#[test]
fn inner_atoms_get_tex_spacing() {
    // \left(x\right) is Inner: a thin space against each ordinary neighbour (LaTeX:
    // a\left(x\right)b is 3.33pt wider than a\mathord{\left(x\right)}b).
    let inner = width(r"a\left(x\right)b");
    let ord = width(r"a{\left(x\right)}b");
    assert!(close(inner - ord, 2.0 * THIN, 0.01), "{inner} - {ord}");
    // the same before punctuation (Inner–Punct is a thin space)
    let punct = width(r"\left(x\right),y") - width(r"{\left(x\right)},y");
    assert!(close(punct, THIN, 0.01), "{punct}");
    // braket's \ket is \mathinner as well; its bar is ordinary, not a fence
    let ket = width(r"a\ket{p}b") - width(r"a{\ket{p}}b");
    assert!(close(ket, 2.0 * THIN, 0.01), "{ket}");
}

#[test]
fn fractions_and_binomials_are_ordinary() {
    // LaTeX braces \frac and \binom: a\frac{1}{2}b is no wider than a\mathord{..}b.
    assert!(close(width(r"a\frac{1}{2}b"), width(r"a{\frac{1}{2}}b"), 1e-4));
    assert!(close(width(r"a\dfrac{1}{2}b"), width(r"a{\dfrac{1}{2}}b"), 1e-4));
}

#[test]
fn padded_relations_carry_amsmath_spacing() {
    // amsmath: \iff is \;\Longleftrightarrow\; — a thick space plus \; on each side.
    // The arrow is two pieces (\Leftarrow\joinrel\Rightarrow): a, ⇐, ⇒, b.
    let c = math(r"a \iff b");
    let (a, l, r, b) = (&c.items[0], &c.items[1], &c.items[2], &c.items[3]);
    let gap_before = l.transform[4] - a.transform[4];
    let gap_after = b.transform[4] - r.transform[4];
    let plain = math(r"a \Longleftrightarrow b");
    let p_before = plain.items[1].transform[4] - plain.items[0].transform[4];
    let p_after = plain.items[3].transform[4] - plain.items[2].transform[4];
    assert!(close(gap_before - p_before, 5.0 / 18.0, 0.01), "{gap_before} {p_before}");
    assert!(close(gap_after - p_after, 5.0 / 18.0, 0.01), "{gap_after} {p_after}");
}

#[test]
fn left_right_follows_texs_delimiter_rule() {
    // \delimiterfactor 901, \delimitershortfall 5pt: around a display fraction (1.343em
    // above, 0.686em below the baseline) TeX takes a delimiter at least
    // max(0.901 * 2 * 1.093, 2 * 1.093 - 0.5) em tall, measured about the axis (0.25em).
    let c = math(r"\left(\frac{1}{2}\right)");
    let paren = c.items.iter().find(|i| !i.rule).unwrap();
    let o = &typeset_batch(&[Request::Math(r"\left(\frac{1}{2}\right)")]).outlines[paren.outline as usize];
    let h = (o.path.bounds[3] - o.path.bounds[1]) * paren.transform[3];
    let need = (0.901f32 * 2.0 * 1.093).max(2.0 * 1.093 - 0.5);
    assert!(h >= need - 0.01, "delimiter {h} em, TeX needs {need}");
}

#[test]
fn aligned_and_cases_rows_follow_tex() {
    // LaTeX: \begin{aligned} a &= b \\ c &= d \end{aligned} is 16.0pt above and 11.0pt
    // below the baseline (struts, \jot, centred on the axis).
    let c = math(r"\begin{aligned} a &= b \\ c &= d \end{aligned}");
    assert!(close(c.height, 1.6, 0.01) && close(c.depth, 1.1, 0.01), "{} {}", c.height, c.depth);
    // a second column pair starts \minalignsep (10pt) after the first: LaTeX 58.13pt
    // against 23.82pt for the first pair alone
    let two = width(r"\begin{aligned} a &= b & x &= y \\ c &= d \end{aligned}");
    let one = width(r"\begin{aligned} a &= b \\ c &= d \end{aligned}");
    let pair = width(r"x = y");
    assert!(close(two - one - pair, 1.0, 0.05), "{two} {one} {pair}");
    // cases: \arraystretch 1.2 struts; one row is 11.5pt above and 6.5pt below
    let c = math(r"\begin{cases} 1 & x \end{cases}");
    assert!(close(c.height, 1.15, 0.01) && close(c.depth, 0.65, 0.01), "{} {}", c.height, c.depth);
    // two rows sit 14.4pt apart (LaTeX's box: 17.5pt + 12.5pt, the brace included); the
    // brace is amsmath's \left\{, so it takes TeX's size (\Bigg, 3.0 em), and so does a
    // delimited matrix's (latex: a 3 x 3 bmatrix's brackets are 3.6 em, the extensible)
    let c = math(r"\begin{cases} 1 & x \\ 100 & y \end{cases}");
    assert!(close(c.height + c.depth, 3.0, 0.01), "{} {}", c.height, c.depth);
    let c = math(r"\begin{bmatrix} 1 & 0 & 0 \\ 0 & 1 & 0 \\ 0 & 0 & 1 \end{bmatrix}");
    assert!(close(c.height + c.depth, 3.6, 0.01), "{} {}", c.height, c.depth);
    // the second column starts a quad after the first
    let ones = math(r"\begin{cases} 1 & x \end{cases}");
    let x = ones.items.iter().rfind(|i| !i.rule).unwrap().transform[4];
    let one_ = ones.items.iter().find(|i| !i.rule && i.transform[4] > 0.2).unwrap().transform[4];
    assert!(x - one_ > 1.4 && x - one_ < 1.6, "{one_} {x}");
}

#[test]
fn primes_after_scripts_attach_to_the_nucleus() {
    // TeX's x_0' is x with subscript 0 and a prime superscript: no parenthesis glyphs.
    let tex = r"x_0' + y_1''";
    let c = math(tex);
    for i in 0..c.items.len() {
        assert!(!["(", ")"].contains(&source(tex, &c, i)), "item {i}: {}", source(tex, &c, i));
    }
    assert_eq!(c.items.len(), 8, "x 0 prime + y 1 prime prime (TeX draws '' as two primes)");
}

// --- K3.d: the height class, against classic `latex` + `dvisvgm` (Manim's template:
// standalone, amsmath, amssymb, align*). Ink in em, y up, from the equation's origin; each
// expectation is a TeX rule or a Computer Modern metric (tftopl) and its probe.

/// Each drawn item: its source text and its exact ink box.
fn inks(tex: &str) -> Vec<(String, [f64; 4])> {
    let b = typeset_batch(&[Request::Math(tex)]);
    let Ok(Output::Content(c)) = &b.results[0] else { panic!("{tex}: {:?}", b.results[0]) };
    c.items
        .iter()
        .filter_map(|it| {
            let ink = b.outlines[it.outline as usize].path.bounds_through(it.transform.map(f64::from))?;
            let (s, e) = it.source;
            Some((tex.get(s as usize..e as usize).unwrap_or("").to_string(), ink))
        })
        .collect()
}

fn ink_of<'a>(v: &'a [(String, [f64; 4])], src: &str) -> Vec<&'a [f64; 4]> {
    v.iter().filter(|(s, _)| s == src).map(|(_, i)| i).collect()
}

fn near(a: f64, b: f64, tol: f64) -> bool {
    (a - b).abs() <= tol
}

#[test]
fn primes_are_superscript_primes() {
    // TeX's ' is ^{\prime}: cmsy7's prime in the superscript. latex: f' puts the prime's
    // ink at [0.441, 0.804] em; Typst's own prime sat at [0.430, 0.748].
    let v = inks("f'");
    let p = ink_of(&v, "'");
    assert_eq!(p.len(), 1, "{v:?}");
    assert!(near(p[0][3], 0.804, 0.01) && near(p[0][1], 0.441, 0.05), "{:?}", p[0]);
    // A run of primes steps by cmsy7's prime width (CHARWD 0.329366 at 7 pt = 0.2306 em;
    // latex: 0.2306), and a following ^{...} joins the same superscript (\prime@s).
    let v = inks("f'''^2");
    let p = ink_of(&v, "'");
    assert_eq!(p.len(), 3, "{v:?}");
    for w in p.windows(2) {
        assert!(near(w[1][0] - w[0][0], 0.2306, 0.001), "{p:?}");
    }
    let two = ink_of(&v, "2")[0];
    assert!(near(two[1], 0.413, 0.002), "the 2 sits on the superscript baseline: {two:?}");
    // A subscript before or after the primes belongs to the same nucleus: x_0' and x'_0
    // are x^{\prime}_0 (latex: both 0.904 em wide, the 0 at x 0.579).
    let (a, b) = (inks("x_0'"), inks("x'_0"));
    let (a0, b0) = (ink_of(&a, "0")[0], ink_of(&b, "0")[0]);
    assert_eq!(a0, b0, "x_0' and x'_0 are one layout");
    assert!(near(a0[0], 0.579, 0.03), "the subscript sits under the prime: {a0:?}");
}

#[test]
fn a_subscript_beside_a_superscript_drops_to_sub2() {
    // Appendix G rule 18d: with a superscript, the subscript's shift is max(v, sub2) with
    // sub2 = 0.247217 em (cmsy10 \fontdimen17). latex: x^2_y puts y's ink at -0.390; alone
    // (rule 18b, sub1 = 0.15) at -0.293.
    let y = |tex: &str| ink_of(&inks(tex), "y")[0][1];
    assert!(near(y("x^2_y"), -0.390, 0.003), "{}", y("x^2_y"));
    assert!(near(y("x_y^2"), -0.390, 0.003), "{}", y("x_y^2"));
    assert!(near(y("x_y"), -0.293, 0.003), "{}", y("x_y"));
    // Rule 18e: scripts closer than 4 rule thicknesses move apart, the subscript first.
    // latex: P^{(k)}_{(j)} puts the subscript's parenthesis at -0.515.
    let v = inks("P^{(k)}_{(j)}");
    let lows: Vec<f64> = ink_of(&v, "(").iter().map(|i| i[1]).collect();
    assert!(lows.iter().any(|&l| near(l, -0.515, 0.005)), "{lows:?}");
}

#[test]
fn script_parameters_come_from_each_styles_symbol_font() {
    // Rule 18 reads sup1/sup2/sup3, sub1 and sub2 from the symbol font of the nucleus's
    // style (cmsy10, cmsy7 at 7 pt, cmsy5 at 5 pt) and sup_drop/sub_drop from the font of
    // the script's style. latex, ink bottoms in em:
    let low = |tex: &str, src: &str, n: usize| ink_of(&inks(tex), src)[n][1];
    // a subscript beside a superscript in script style drops to cmsy7's sub2 (0.285714 at
    // 7 pt), not cmsy10's: the inner y at 0.1104
    assert!(near(low("Q+x^{x^2_y}", "y", 0), 0.1104, 0.001), "{}", low("Q+x^{x^2_y}", "y", 0));
    // a superscript of a script-style nucleus rises by cmsy7's sup2 (0.431115): y at 0.6122
    assert!(near(low("Q+x^{x^y}", "y", 0), 0.6122, 0.001), "{}", low("Q+x^{x^y}", "y", 0));
    // a text-style superscript (a display fraction's numerator) rises by sup2, not sup1:
    // latex puts the 2 0.3739 above the x's bottom
    let v = inks(r"\frac{x^2}{y}");
    let d = ink_of(&v, "2")[0][1] - ink_of(&v, "x")[0][1];
    assert!(near(d, 0.3739, 0.001), "{d}");
    // a superscript on a tall nucleus sits sup_drop below its top, sup_drop being cmsy7's
    // (0.353171 at 7 pt = 0.2472 em): latex puts the 2's bottom 0.2472 under the
    // delimiter's top
    let v = inks(r"\left(\frac{1}{2}\right)^2");
    let top = v.iter().filter(|(s, _)| s.ends_with(')')).map(|(_, i)| i[3]).fold(f64::MIN, f64::max);
    let sup = ink_of(&v, "2").iter().map(|i| i[1]).fold(f64::MIN, f64::max);
    let d = top - sup;
    // the nucleus's height is the delimiter's TFM box, as TeX's (rule 18a reads boxes)
    assert!(near(d, 0.2472, 0.0005), "{d}");
}

/// Each drawn item: its source text and its origin's y (its baseline), in em, y up.
fn baselines(tex: &str) -> Vec<(String, f64)> {
    let b = typeset_batch(&[Request::Math(tex)]);
    let Ok(Output::Content(c)) = &b.results[0] else { panic!("{tex}: {:?}", b.results[0]) };
    c.items
        .iter()
        .map(|it| {
            let (s, e) = it.source;
            (tex.get(s as usize..e as usize).unwrap_or("").to_string(), f64::from(it.transform[5]))
        })
        .collect()
}

#[test]
fn scripts_are_placed_by_their_tex_boxes() {
    // Rule 18 reads boxes: the nucleus's height and depth (18a), the superscript's depth
    // (18c, 18e) and the subscript's height (18b, 18e), which TeX takes from each
    // character's TFM box, not its ink. cmsy7's minus is 0.8333 pt deep though its ink
    // sits on the axis, so in E_{21}^{-1} the scripts are closer than 4θ and rule 18e
    // fires: the subscript drops to close the gap, then both rise by ψ. Read from the
    // ink, the superscript stood 0.0149 em low and the subscript 0.0194 em high (C3 V12:
    // 1.25 px at font size 52, 1080p). Baselines from LaTeX's \showbox (Manim's preamble,
    // TeX Live 2026), in em from the nucleus's baseline, y up; each source text's
    // baselines compared in sorted order.
    let cases: &[(&str, &[(&str, f64)])] = &[
        ("E_{21}^{-1}", &[("E", 0.0), ("-", 0.427776), ("1", 0.427776), ("2", -0.26666), ("1", -0.26666)]),
        ("E_{32}^{-1}", &[("-", 0.427776), ("3", -0.26666), ("2", -0.26666)]),
        ("x_1^{-1}", &[("-", 0.427776), ("1", 0.427776), ("1", -0.26666)]),
        // a superscript alone (18c), a minus in it included
        ("E^{-1}", &[("-", 0.412892), ("1", 0.412892)]),
        ("x^2", &[("2", 0.412892)]),
        ("e^{-x}", &[("-", 0.412892), ("x", 0.412892)]),
        ("x^{n+1}", &[("n", 0.412892), ("+", 0.412892), ("1", 0.412892)]),
        // a subscript alone (18b)
        ("x_1", &[("1", -0.149998)]),
        ("E_{21}", &[("2", -0.149998), ("1", -0.149998)]),
        ("a_{n+1}", &[("n", -0.149998), ("+", -0.149998), ("1", -0.149998)]),
        // both, the gap wide enough (18d) or not (18e)
        ("x_1^2", &[("2", 0.412892), ("1", -0.247217)]),
        ("x_{ij}^{2}", &[("2", 0.412892), ("i", -0.247217), ("j", -0.247217)]),
        ("P^{(k)}_{(j)}", &[("k", 0.519442), ("j", -0.340549)]),
        ("a_1^{(H)}", &[("H", 0.519442), ("1", -0.26666)]),
        ("z_{1}^{-}", &[("-", 0.427777), ("1", -0.266659)]),
        // a tall nucleus (18a): its box's height less sup_drop, its depth plus sub_drop.
        // The fraction's numerator is read relative to: rule 15 shifts it by the MATH
        // table's 0.677 where TeX's num1 is 0.676508.
        (r"{\frac{a}{b}}^2", &[("a", 0.676508), ("2", 0.859842)]),
        (r"\left(\frac{1}{2}\right)_1^2", &[("2", 1.202791), ("1", -1.00001)]),
        // a nucleus that is not one character is a box (18a): an operator name, a text
        (r"\log_2 x", &[("2", -0.244443)]),
        (r"\log_{10} x", &[("1", -0.244443), ("0", -0.244443)]),
        (r"\sin^2 x", &[("2", 0.420639)]),
        (r"\cosh^2 x", &[("2", 0.447224)]),
        (r"\mathrm{m/s}^2", &[("2", 0.50278)]),
        (r"\mathrm{min}^{-1}", &[("-", 0.420639)]),
        // a text's box is its characters', not its line's
        (r"\text{ m}^2", &[("2", 0.412892)]),
        // ... but a braced group of one ordinary atom is that atom (TeX §1186), a number's
        // scripts go on its last digit, and TeX makes one character of a styled letter and
        // of an accented letter with scripts
        ("{a}^2", &[("2", 0.412892)]),
        (r"\textstyle 10^2", &[("2", 0.362892)]),
        (r"\mathbf{A}^2", &[("2", 0.412892)]),
        (r"\mathrm{d}^2", &[("2", 0.412892)]),
        (r"\hat{x}^2", &[("2", 0.412892)]),
        (r"\hat{A}^2", &[("2", 0.412892)]),
        (r"\operatorname{sgn}_1", &[("1", -0.244443)]),
        // a delimiter TeX assembles from pieces: its box spans them all
        (r"\left(\begin{matrix}a\\b\\c\\d\end{matrix}\right)^2", &[("2", 2.402803)]),
        // a large operator's scripts in text style, and an integral's, from its TFM box
        (r"\textstyle\sum_{n=1}^\infty a", &[("\\infty", 0.502786), ("n", -0.300005)]),
        (r"\oint_C f", &[("C", -0.911122)]),
        // ... and in script style (cmex7's proportions)
        (r"x^{\sum_{i=1}^n a}", &[("n", 0.714671), ("i", 0.187887), ("a", 0.412892)]),
        // each style: the nucleus's style picks the symbol font
        (r"\textstyle x^2", &[("2", 0.362892)]),
        (r"\textstyle E_{21}^{-1}", &[("-", 0.427776), ("2", -0.26666)]),
        (r"\scriptstyle E_{21}^{-1}", &[("-", 0.324446), ("2", -0.217103)]),
        (r"\scriptscriptstyle E_{21}^{-1}", &[("-", 0.255557), ("2", -0.247137)]),
        ("x^{E_{21}^{-1}}", &[("E", 0.412892), ("-", 0.737338), ("2", 0.195789)]),
    ];
    let mut bad = Vec::new();
    for (tex, want) in cases {
        let mut got = baselines(tex);
        if tex.contains(r"\frac{a}") {
            // baselines from the numerator's, on both sides
            let a = got.iter().find(|(s, _)| s == "a").map(|(_, y)| *y).unwrap() - 0.676508;
            got.iter_mut().for_each(|(_, y)| *y -= a);
        }
        let mut texts: Vec<&str> = want.iter().map(|(s, _)| *s).collect();
        texts.dedup();
        for text in texts {
            let mut w: Vec<f64> = want.iter().filter(|(s, _)| *s == text).map(|(_, y)| *y).collect();
            let mut g: Vec<f64> = got.iter().filter(|(s, _)| s == text).map(|(_, y)| *y).collect();
            // a text set more often than the case lists (a fraction's digits) is matched by
            // the listed baselines nearest
            if g.len() != w.len() {
                g.retain(|y| w.iter().any(|x| near(*x, *y, 0.01)));
            }
            w.sort_by(f64::total_cmp);
            g.sort_by(f64::total_cmp);
            let ok = g.len() == w.len() && g.iter().zip(&w).all(|(a, b)| near(*a, *b, 5e-5));
            if !ok {
                bad.push(format!("{tex} {text}: latex {w:?}, here {g:?}"));
            }
        }
    }
    assert!(bad.is_empty(), "{}", bad.join("\n"));
}

#[test]
fn a_decorated_nucleus_is_a_box() {
    // TeX's overline and underline are boxes (rules 9 and 10) with θ of clearance beyond the
    // rule, so a superscript sits sup_drop (cmsy7's, 0.247220 em) below the rule's top plus
    // θ, a subscript sub_drop (0.05 em) below its bottom less θ. latex: \overline{A}^2
    // puts the 2 at 0.636101, \underline{y}_1 the 1 at -0.444432, and \sqrt{2}^2 the 2 at
    // 0.708817; each is read against the rule this layout draws too.
    let rule = |tex: &str| {
        let b = typeset_batch(&[Request::Math(tex)]);
        let Ok(Output::Content(c)) = &b.results[0] else { panic!("{tex}") };
        let it = c.items.iter().find(|it| it.rule).expect("a rule");
        b.outlines[it.outline as usize].path.bounds_through(it.transform.map(f64::from)).unwrap()
    };
    let y = |tex: &str, src: &str| baselines(tex).into_iter().find(|(s, _)| s == src).unwrap().1;
    let u = y(r"\overline{A}^2", "2");
    assert!(near(u, 0.636101, 5e-5), "{u}");
    let top = rule(r"\overline{A}^2")[3];
    assert!(near(u, top + 0.04 - 0.247220, 5e-5), "{u} {top}");
    let v = y(r"\underline{y}_1", "1");
    assert!(near(v, -0.444432, 5e-5), "{v}");
    let bottom = rule(r"\underline{y}_1")[1];
    assert!(near(v, bottom - 0.04 - 0.05, 5e-5), "{v} {bottom}");
    // a radical's box holds θ of clearance over its rule too (rule 11)
    let u = baselines(r"\sqrt{2}^2").into_iter().filter(|(s, _)| s == "2").map(|(_, y)| y).fold(f64::MIN, f64::max);
    assert!(near(u, 0.708817, 5e-5), "{u}");
    let top = rule(r"\sqrt{2}^2")[3];
    assert!(near(u, top + 0.04 - 0.247220, 5e-5), "{u} {top}");
}

/// Each drawn mark: its source text, whether it is a rule, and its exact ink box (em, y up).
fn marks(tex: &str) -> Vec<(String, bool, [f64; 4])> {
    let b = typeset_batch(&[Request::Math(tex)]);
    let Ok(Output::Content(c)) = &b.results[0] else { panic!("{tex}: {:?}", b.results[0]) };
    c.items
        .iter()
        .filter_map(|it| {
            let ink = b.outlines[it.outline as usize].path.bounds_through(it.transform.map(f64::from))?;
            let (s, e) = it.source;
            Some((tex.get(s as usize..e as usize).unwrap_or("").to_string(), it.rule, ink))
        })
        .collect()
}

/// LaTeX's marks, case by case (the case, its tolerance across, and per mark its source text
/// here, whether it is a rule, whether its left edge is pinned, and LaTeX's ink box): each
/// is met by the nearest mark of that source text and kind, its bottom and top within
/// 5e-5 em and, where pinned, its left edge within the case's tolerance.
type MarkCase<'a> = (&'a str, f64, &'a [(&'a str, bool, bool, [f64; 4])]);

fn assert_marks(cases: &[MarkCase]) {
    let mut bad = Vec::new();
    for (tex, xtol, want) in cases {
        let mut got = marks(tex);
        for (src, rule, pin, w) in *want {
            let best = got
                .iter()
                .enumerate()
                .filter(|(_, (s, r, _))| s == src && r == rule)
                .min_by(|(_, a), (_, b)| {
                    let d = |g: &[f64; 4]| g.iter().zip(w).map(|(p, q)| (p - q).abs()).fold(0.0, f64::max);
                    d(&a.2).total_cmp(&d(&b.2))
                })
                .map(|(i, _)| i);
            let Some(i) = best else {
                bad.push(format!("{tex}: no mark {src}"));
                continue;
            };
            let (_, _, g) = got.remove(i);
            let ok = near(g[1], w[1], 5e-5) && near(g[3], w[3], 5e-5) && (!pin || near(g[0], w[0], *xtol));
            if !ok {
                bad.push(format!("{tex} {src}{}: latex {w:?}, here {g:?}", if *rule { " (rule)" } else { "" }));
            }
        }
    }
    assert!(bad.is_empty(), "{}", bad.join("\n"));
}

#[test]
fn radicals_are_set_by_rule_11_on_tex_boxes() {
    // Rule 11 on TeX's boxes (tex.web §737): the radicand's TFM box x, the clearance φ (θ +
    // σ5/4 in display style, θ + θ/4 otherwise), the first sign of TeX's chain whose TFM
    // height plus depth covers h + d + φ + θ, φ widened by half of what the sign's depth
    // exceeds, the rule the sign's TFM height thick on its reference point; an index after
    // amsmath's \root. Each size of the chain: cmsy10's surd (1 em), cmex10's 1.2, 1.8 (where
    // the face's ink chose its own 1.4 em size), 2.4 and 3 em, the recipe above it (one
    // mark, its pieces' union); in text style; in scripts, cmsy7's, then cmsy10's before
    // cmex's (var_delimiter, tex.web §708), and cmsy5's; with an index; over \rightarrow,
    // whose negative TFM depth TeX's box does not keep. Then the two bodies
    // of the public corpus whose radical the placement census found 0.6 px off once the
    // radicand's script sat by TeX's boxes (the sign was sized by the radicand's ink): their
    // radical's marks, the fraction inside being rule 15's (its own row).
    // Marks from LaTeX's \showbox (Manim's preamble, TeX Live 2026) and the characters'
    // Type 1 ink. A left edge is pinned within 5e-5 em where the face advances before it
    // are TFM-exact, else 1e-3 (they are TFM widths rounded to 1/1000 em); in the cases
    // with \Bigg and \left the delimiters' own widths differ (rule 19's row), so only the
    // radical's marks are pinned across.
    assert_marks(&[
        (r"\sqrt{2}", 5e-5, &[
            (r"\sqrt{2}", false, true, [0.073000, -0.083960, 0.853000, 0.916040]),
            (r"2", false, true, [0.883336, 0.000000, 1.282336, 0.666000]),
            (r"\sqrt{2}", true, true, [0.833336, 0.876040, 1.333338, 0.916038]),
        ]),
        (r"\textstyle\sqrt{2}", 5e-5, &[
            (r"\sqrt{2}", false, true, [0.073000, -0.132778, 0.853000, 0.867222]),
            (r"2", false, true, [0.883336, 0.000000, 1.282336, 0.666000]),
            (r"\sqrt{2}", true, true, [0.833336, 0.827221, 1.333338, 0.867219]),
        ]),
        (r"\sqrt{(x)}", 1e-3, &[
            (r"\sqrt{(x)}", false, true, [0.110000, -0.256175, 1.020000, 0.943825]),
            (r"(", false, true, [1.099002, -0.250000, 1.331002, 0.750000]),
            (r"x", false, true, [1.417892, -0.011000, 1.915892, 0.442000]),
            (r")", false, true, [2.017420, -0.250000, 2.249420, 0.750000]),
            (r"\sqrt{(x)}", true, true, [1.000002, 0.903825, 2.349309, 0.943823]),
        ]),
        (r"\sqrt{\big(x\big)}", 1e-3, &[
            (r"\sqrt{\big(x\big)}", false, true, [0.110000, -0.556173, 1.020000, 1.243827]),
            (r"(", false, true, [1.152002, -0.348993, 1.413002, 0.850007]),
            (r"x", false, true, [1.487338, -0.011000, 1.985338, 0.442000]),
            (r")", false, true, [2.073866, -0.348993, 2.334866, 0.850007]),
            (r"\sqrt{\big(x\big)}", true, true, [1.000002, 1.203827, 2.488201, 1.243825]),
        ]),
        (r"\sqrt{\Big(x\Big)}", 1e-3, &[
            (r"\sqrt{\Big(x\Big)}", false, true, [0.111000, -0.856170, 1.020000, 1.543830]),
            (r"(", false, true, [1.180002, -0.648990, 1.560002, 1.150010]),
            (r"x", false, true, [1.626225, -0.011000, 2.124225, 0.442000]),
            (r")", false, true, [2.204753, -0.648990, 2.584753, 1.150010]),
            (r"\sqrt{\Big(x\Big)}", true, true, [1.000002, 1.503830, 2.765975, 1.543828]),
        ]),
        (r"\sqrt{\bigg(x\bigg)}", 1e-3, &[
            (r"\sqrt{\bigg(x\bigg)}", false, true, [0.111000, -1.156167, 1.020000, 1.843833]),
            (r"(", false, true, [1.208002, -0.948986, 1.700002, 1.450014]),
            (r"x", false, true, [1.765117, -0.010999, 2.263117, 0.442001]),
            (r")", false, true, [2.342645, -0.948986, 2.834645, 1.450014]),
            (r"\sqrt{\bigg(x\bigg)}", true, true, [1.000002, 1.803833, 3.043758, 1.843831]),
        ]),
        (r"\sqrt{\Bigg(x\Bigg)}", 5e-5, &[
            (r"(", false, false, [1.291559, -1.248984, 1.812559, 1.750016]),
            (r"x", false, false, [1.876228, -0.011000, 2.374228, 0.442000]),
            (r")", false, false, [2.452756, -1.248984, 2.973756, 1.750016]),
            (r"\sqrt{\Bigg(x\Bigg)}", false, true, [0.111000, -1.456183, 1.076000, 2.143836]),
            (r"\sqrt{\Bigg(x\Bigg)}", true, true, [1.055559, 2.103836, 3.210424, 2.143834]),
        ]),
        (r"x^{\sqrt{2}}", 1e-3, &[
            (r"x", false, true, [0.029000, -0.011000, 0.527000, 0.442000]),
            (r"\sqrt{2}", false, true, [0.637328, 0.326997, 1.244928, 1.026997]),
            (r"2", false, true, [1.272575, 0.412892, 1.581975, 0.877692]),
            (r"\sqrt{2}", true, true, [1.228475, 0.992697, 1.627088, 1.026695]),
        ]),
        (r"x^{\sqrt{(x)}}", 1e-3, &[
            (r"x", false, true, [0.029000, -0.011000, 0.527000, 0.442000]),
            (r"\sqrt{(x)}", false, true, [0.644528, 0.129142, 1.424528, 1.129142]),
            (r"(", false, true, [1.485364, 0.238591, 1.667364, 0.937891]),
            (r"x", false, true, [1.750966, 0.405891, 2.125466, 0.721591]),
            (r")", false, true, [2.220540, 0.238591, 2.401840, 0.937891]),
            (r"\sqrt{(x)}", true, true, [1.404864, 1.089141, 2.483340, 1.129139]),
        ]),
        (r"x^{y^{\sqrt{2}}}", 1e-3, &[
            (r"x", false, true, [0.029000, -0.011000, 0.527000, 0.442000]),
            (r"y", false, true, [0.604428, 0.270092, 0.963528, 0.721592]),
            (r"\sqrt{2}", false, true, [1.074204, 0.654959, 1.565204, 1.154959]),
            (r"2", false, true, [1.596324, 0.714671, 1.845324, 1.047671]),
            (r"\sqrt{2}", true, true, [1.550824, 1.126959, 1.891107, 1.154959]),
        ]),
        (r"\sqrt[3]{x}", 1e-3, &[
            (r"3", false, true, [0.317771, 0.383916, 0.577771, 0.727916]),
            (r"\sqrt[3]{x}", false, true, [0.135512, -0.190904, 0.915512, 0.809096]),
            (r"x", false, true, [0.924848, -0.011000, 1.422848, 0.442000]),
            (r"\sqrt[3]{x}", true, true, [0.895848, 0.769096, 1.467375, 0.809094]),
        ]),
        (r"\sqrt[n]{a+b}", 1e-3, &[
            (r"n", false, true, [0.323271, 0.497752, 0.673271, 0.724252]),
            (r"\sqrt[n]{a+b}", false, true, [0.235628, -0.100625, 1.015628, 0.899375]),
            (r"a", false, true, [1.035964, -0.011000, 1.493964, 0.442000]),
            (r"+", false, true, [1.802771, -0.083000, 2.467771, 0.583000]),
            (r"b", false, true, [2.793769, -0.011000, 3.161769, 0.694000]),
            (r"\sqrt[n]{a+b}", true, true, [0.995964, 0.859374, 3.175932, 0.899372]),
        ]),
        (r"\sqrt[10]{2}", 1e-3, &[
            (r"1", false, true, [0.349271, 0.523250, 0.554771, 0.856250]),
            (r"0", false, true, [0.657555, 0.512250, 0.918555, 0.856250]),
            (r"\sqrt[10]{2}", false, true, [0.475795, -0.083960, 1.255795, 0.916040]),
            (r"2", false, true, [1.286131, 0.000000, 1.685131, 0.666000]),
            (r"\sqrt[10]{2}", true, true, [1.236131, 0.876040, 1.736133, 0.916038]),
        ]),
        (r"\sqrt{1+\left(\frac{-1}{x^2}\right)^2}", 1e-3, &[
            (r"\sqrt{1+\left(\frac{-1}{x^2}\right)^2}", false, true, [0.111000, -1.054221, 1.020000, 1.945779]),
            (r"\sqrt{1+\left(\frac{-1}{x^2}\right)^2}", true, true, [1.000002, 1.905778, 6.160840, 1.945776]),
        ]),
        (r"\int_{1}^{\infty} 2\pi\frac{1}{x} \sqrt{1+\left ( \frac{-1}{x^2} \right )^2} dx", 1e-3, &[
            (r"\sqrt{1+\left ( \frac{-1}{x^2} \right )^2}", false, true, [4.042322, -1.054221, 4.951322, 1.945779]),
            (r"\sqrt{1+\left ( \frac{-1}{x^2} \right )^2}", true, true, [4.931324, 1.905778, 10.092162, 1.945776]),
        ]),
        (r"\sqrt{\rightarrow}", 5e-5, &[
            (r"\sqrt{\rightarrow}", false, true, [0.073000, -0.222744, 0.853000, 0.777256]),
            (r"\rightarrow", false, true, [0.888336, -0.011000, 1.776336, 0.511000]),
            (r"\sqrt{\rightarrow}", true, true, [0.833336, 0.737256, 1.833338, 0.777254]),
        ]),
    ]);
}

#[test]
fn accents_are_set_by_rule_12_on_tex_boxes() {
    // Rule 12 (tex.web §738): the accent's box (its character's width plus italic
    // correction) centred on the base's (a character's holds its italic correction), moved
    // right by the base character's skew, its kern with its font's skew character (cmmi's
    // '177, cmsy's '060; none for cmr, cmbx or a box); and set on the base's TeX height h
    // less min(h, x-height). Short and tall bases, a base with depth, cmmi's \vec (its box
    // 0.65 em with its italic correction), calligraphic skew, an upright Greek letter (no
    // skew), a bold letter (no skew, its box holding its italic correction), two letters or
    // a letter and a space (boxes, no skew), the wide accents (cmex10's, and msbm10's over
    // a base wider than 2 em, set by msbm's own x-height, 0.462964 em), and an accented
    // letter with a prime or a subscript; and what follows a bold base: a letter where the
    // base's box (with its italic correction) ends, a subscript where its character does. Marks as in
    // radicals_are_set_by_rule_11_on_tex_boxes.
    assert_marks(&[
        (r"\hat{x}", 1e-3, &[
            (r"\hat{x}", false, true, [0.179542, 0.540000, 0.446542, 0.694000]),
            (r"x", false, true, [0.029000, -0.011000, 0.527000, 0.442000]),
        ]),
        (r"\hat{A}", 5e-5, &[
            (r"\hat{A}", false, true, [0.379893, 0.792777, 0.646893, 0.946777]),
            (r"A", false, true, [0.035000, 0.000000, 0.721000, 0.716000]),
        ]),
        (r"\hat{f}", 1e-3, &[
            (r"\hat{f}", false, true, [0.331285, 0.803890, 0.598285, 0.957890]),
            (r"f", false, true, [0.053000, -0.205000, 0.552000, 0.705000]),
        ]),
        (r"\vec{v}", 1e-3, &[
            (r"\vec{v}", false, true, [0.143170, 0.516000, 0.586170, 0.714000]),
            (r"v", false, true, [0.029000, -0.011000, 0.468000, 0.442000]),
        ]),
        (r"\vec{E}", 1e-3, &[
            (r"\vec{E}", false, true, [0.336343, 0.768777, 0.779343, 0.966777]),
            (r"E", false, true, [0.038000, 0.000000, 0.763778, 0.680000]),
        ]),
        (r"\vec{F}", 5e-5, &[
            (r"\vec{F}", false, true, [0.329400, 0.768777, 0.772400, 0.966777]),
            (r"F", false, true, [0.038000, 0.000000, 0.748778, 0.680000]),
        ]),
        (r"\dot{R}", 5e-5, &[
            (r"\dot{R}", false, true, [0.412954, 0.815777, 0.519954, 0.921777]),
            (r"R", false, true, [0.041000, -0.022000, 0.755000, 0.683000]),
        ]),
        (r"\bar{\mathcal{A}}", 1e-3, &[
            (r"\bar{\mathcal{A}}", false, true, [0.412686, 0.811778, 0.773686, 0.842778]),
            (r"A", false, true, [0.027000, -0.049999, 0.798000, 0.722001]),
        ]),
        (r"\hat{\Gamma}", 5e-5, &[
            (r"\hat{\Gamma}", false, true, [0.178500, 0.792777, 0.445500, 0.946777]),
            (r"\Gamma", false, true, [0.033000, 0.000000, 0.582000, 0.680000]),
        ]),
        (r"\hat{\mathbf{v}}", 5e-5, &[
            (r"\hat{\mathbf{v}}", false, true, [0.177456, 0.553890, 0.444456, 0.707890]),
            (r"v", false, true, [0.026000, -0.004000, 0.580000, 0.444000]),
        ]),
        (r"\hat{xy}", 1e-3, &[
            (r"\hat{xy}", false, true, [0.414843, 0.540000, 0.681843, 0.694000]),
            (r"x", false, true, [0.029000, -0.011000, 0.527000, 0.442000]),
            (r"y", false, true, [0.600528, -0.205000, 1.061528, 0.442000]),
        ]),
        (r"\tilde{f}", 1e-3, &[
            (r"\tilde{f}", false, true, [0.298285, 0.838890, 0.631285, 0.931890]),
            (r"f", false, true, [0.053000, -0.205000, 0.552000, 0.705000]),
        ]),
        (r"\ddot{y}", 5e-5, &[
            (r"\ddot{y}", false, true, [0.171637, 0.569000, 0.464637, 0.669000]),
            (r"y", false, true, [0.029000, -0.205000, 0.490000, 0.442000]),
        ]),
        (r"\check{c}", 1e-3, &[
            (r"\check{c}", false, true, [0.139935, 0.516000, 0.402935, 0.638000]),
            (r"c", false, true, [0.041000, -0.011000, 0.430000, 0.442000]),
        ]),
        (r"\widehat{a}", 1e-3, &[
            (r"\widehat{a}", false, true, [-0.018484, 0.562000, 0.547516, 0.744000]),
            (r"a", false, true, [0.040000, -0.011000, 0.498000, 0.442000]),
        ]),
        (r"\widehat{AB}", 1e-3, &[
            (r"\widehat{AB}", false, true, [0.054118, 0.827777, 1.503118, 1.024777]),
            (r"A", false, true, [0.035000, 0.000000, 0.721000, 0.716000]),
            (r"B", false, true, [0.792002, 0.000000, 1.506002, 0.683000]),
        ]),
        (r"\widetilde{xyz}", 1e-3, &[
            (r"\widetilde{xyz}", false, true, [0.081136, 0.623000, 1.524136, 0.750000]),
            (r"x", false, true, [0.029000, -0.011000, 0.527000, 0.442000]),
            (r"y", false, true, [0.600528, -0.205000, 1.061528, 0.442000]),
            (r"z", false, true, [1.140688, -0.011000, 1.564688, 0.442000]),
        ]),
        (r"\widehat{AFB}", 1e-3, &[
            (r"\widehat{AFB}", false, true, [-0.007356, 0.809367, 2.346644, 1.067367]),
            (r"A", false, true, [0.035000, 0.000000, 0.721000, 0.716000]),
            (r"F", false, true, [0.788002, 0.000000, 1.498780, 0.680000]),
            (r"B", false, true, [1.573949, 0.000000, 2.287949, 0.683000]),
        ]),
        (r"\widetilde{AFB}", 1e-3, &[
            (r"\widetilde{AFB}", false, true, [0.003644, 0.899368, 2.335644, 1.120368]),
            (r"A", false, true, [0.035000, 0.000001, 0.721000, 0.716001]),
            (r"F", false, true, [0.788002, 0.000001, 1.498780, 0.680001]),
            (r"B", false, true, [1.573949, 0.000001, 2.287949, 0.683001]),
        ]),
        (r"\vec{p\,}", 1e-3, &[
            (r"\vec{p\,}", false, true, [0.189985, 0.516000, 0.632985, 0.714000]),
            (r"p", false, true, [-0.032000, -0.194000, 0.490000, 0.442000]),
        ]),
        (r"\hat{x}'", 1e-3, &[
            (r"\hat{x}", false, true, [0.179542, 0.540000, 0.446542, 0.694000]),
            (r"x", false, true, [0.029000, -0.011000, 0.527000, 0.442000]),
            (r"'", false, true, [0.605128, 0.441592, 0.780828, 0.804192]),
        ]),
        (r"\tilde{x}_0", 1e-3, &[
            (r"\tilde{x}", false, true, [0.146542, 0.575000, 0.479542, 0.668000]),
            (r"x", false, true, [0.029000, -0.011000, 0.527000, 0.442000]),
            (r"0", false, true, [0.607928, -0.163998, 0.932728, 0.314802]),
        ]),
        (r"\hat{\mathbf{v}}x", 1e-3, &[
            (r"\hat{\mathbf{v}}", false, true, [0.177456, 0.553890, 0.444456, 0.707890]),
            (r"v", false, true, [0.026000, -0.004000, 0.580000, 0.444000]),
            (r"x", false, true, [0.651914, -0.011000, 1.149914, 0.442000]),
        ]),
        (r"\widehat{\mathbf{v}}x", 1e-3, &[
            (r"\widehat{\mathbf{v}}", false, true, [0.028679, 0.575890, 0.594679, 0.757890]),
            (r"v", false, true, [0.026000, -0.004000, 0.580000, 0.444000]),
            (r"x", false, true, [0.651914, -0.011000, 1.149914, 0.442000]),
        ]),
        (r"\hat{\mathbf{v}}_i", 1e-3, &[
            (r"\hat{\mathbf{v}}", false, true, [0.177456, 0.553890, 0.444456, 0.707890]),
            (r"v", false, true, [0.026000, -0.004000, 0.580000, 0.444000]),
            (r"i", false, true, [0.639841, -0.156998, 0.851941, 0.314102]),
        ]),
        (r"\hat{\mathbf{v}}^2", 1e-3, &[
            (r"\hat{\mathbf{v}}", false, true, [0.177456, 0.553890, 0.444456, 0.707890]),
            (r"v", false, true, [0.026000, -0.004000, 0.580000, 0.444000]),
            (r"2", false, true, [0.667014, 0.412892, 0.976414, 0.877692]),
        ]),
        (r"\hat{\mathbf{v}}_i x", 1e-3, &[
            (r"\hat{\mathbf{v}}", false, true, [0.177456, 0.553890, 0.444456, 0.707890]),
            (r"v", false, true, [0.026000, -0.004000, 0.580000, 0.444000]),
            (r"i", false, true, [0.639841, -0.156998, 0.851941, 0.314102]),
            (r"x", false, true, [0.968870, -0.011000, 1.466870, 0.442000]),
        ]),
    ]);
}

#[test]
fn overlines_and_underlines_are_set_by_rules_9_and_10_on_tex_boxes() {
    // Rules 9 and 10 (tex.web §734-735): the rule θ thick, 3θ above the base's TeX height or
    // below its TeX depth, across the base's box (an underline under a slanted letter
    // included, which Typst cut short by its italic correction); nested, in text style, and
    // over a symbol whose TFM depth is below zero (\rightarrow), whose box TeX packs from
    // the baseline.
    // Marks as in radicals_are_set_by_rule_11_on_tex_boxes.
    assert_marks(&[
        (r"\overline{Q}", 5e-5, &[
            (r"Q", false, true, [0.049000, -0.194001, 0.740000, 0.704999]),
            (r"\overline{Q}", true, true, [0.000000, 0.803324, 0.790555, 0.843322]),
        ]),
        (r"\overline{x}", 5e-5, &[
            (r"x", false, true, [0.029000, -0.011000, 0.527000, 0.442000]),
            (r"\overline{x}", true, true, [0.000000, 0.550548, 0.571527, 0.590546]),
        ]),
        (r"\overline{AB}", 5e-5, &[
            (r"A", false, true, [0.035000, -0.000001, 0.721000, 0.715999]),
            (r"B", false, true, [0.792002, -0.000001, 1.506002, 0.682999]),
            (r"\overline{AB}", true, true, [0.000000, 0.803324, 1.558682, 0.843322]),
        ]),
        (r"\underline{y}", 5e-5, &[
            (r"y", false, true, [0.029000, -0.205000, 0.490000, 0.442000]),
            (r"\underline{y}", true, true, [0.000000, -0.354436, 0.526160, -0.314438]),
        ]),
        (r"\underline{AB}", 5e-5, &[
            (r"A", false, true, [0.035000, 0.000000, 0.721000, 0.716000]),
            (r"B", false, true, [0.792002, 0.000000, 1.506002, 0.683000]),
            (r"\underline{AB}", true, true, [0.000000, -0.159992, 1.558682, -0.119994]),
        ]),
        (r"\overline{\overline{x}}", 5e-5, &[
            (r"x", false, true, [0.029000, -0.011001, 0.527000, 0.441999]),
            (r"\overline{\overline{x}}", true, true, [0.000000, 0.750537, 0.571527, 0.790535]),
            (r"\overline{x}", true, true, [0.000000, 0.550547, 0.571527, 0.590545]),
        ]),
        (r"\textstyle\overline{x}", 5e-5, &[
            (r"x", false, true, [0.029000, -0.011000, 0.527000, 0.442000]),
            (r"\overline{x}", true, true, [0.000000, 0.550548, 0.571527, 0.590546]),
        ]),
        (r"\underline{\rightarrow}", 5e-5, &[
            (r"\rightarrow", false, true, [0.055000, -0.011000, 0.943000, 0.511000]),
            (r"\underline{\rightarrow}", true, true, [0.000000, -0.159992, 1.000002, -0.119994]),
        ]),
        (r"\overline{\rightarrow}", 5e-5, &[
            (r"\rightarrow", false, true, [0.055000, -0.011001, 0.943000, 0.510999]),
            (r"\overline{\rightarrow}", true, true, [0.000000, 0.486868, 1.000002, 0.526866]),
        ]),
    ]);
}

#[test]
fn limits_are_placed_by_their_tex_boxes() {
    // Rule 13a on TeX's boxes: an upper limit max(ξ1 + d, ξ3) above the operator's box, a
    // lower limit max(ξ2 + h, ξ4) below it (big_op_spacing1..4). Baselines from LaTeX's
    // \showbox, in em, y up.
    let cases: &[(&str, &[(&str, f64)])] = &[
        (r"\sum_{n=1}^\infty a", &[("\\infty", 1.250004), ("n", -1.167783), ("=", -1.167783)]),
        (r"\sum\limits_{i=1}^{n} p", &[("n", 1.250004), ("i", -1.179865)]),
        (r"\prod_i x", &[("i", -1.179865)]),
        (r"\bigcup_{i} A", &[("i", -1.179865)]),
        (r"\lim_{x\to 2} g", &[("x", -0.617777), ("2", -0.617777)]),
        (r"\max_{x} f", &[("x", -0.6)]),
    ];
    let mut bad = Vec::new();
    for (tex, want) in cases {
        let got = baselines(tex);
        for (text, y) in *want {
            // the limit's glyph of that text (the base's own letters sit at 0)
            let g: Vec<f64> = got.iter().filter(|(s, gy)| s == text && gy.abs() > 0.1).map(|(_, y)| *y).collect();
            if !(g.len() == 1 && near(g[0], *y, 2e-5)) {
                bad.push(format!("{tex} {text}: latex {y}, here {g:?}"));
            }
        }
    }
    assert!(bad.is_empty(), "{}", bad.join("\n"));
}

/// Each drawn item: its source text and its origin's x, in em.
fn origins(tex: &str) -> Vec<(String, f64)> {
    let b = typeset_batch(&[Request::Math(tex)]);
    let Ok(Output::Content(c)) = &b.results[0] else { panic!("{tex}: {:?}", b.results[0]) };
    c.items
        .iter()
        .map(|it| {
            let (s, e) = it.source;
            (tex.get(s as usize..e as usize).unwrap_or("").to_string(), f64::from(it.transform[4]))
        })
        .collect()
}

#[test]
fn scripts_follow_the_italic_correction() {
    // TeX's rules 17 and 18: a subscript starts at the character's width w, a superscript
    // at w + δ (its italic correction, cmmi's CHARIC); an integral's scripts likewise
    // (cmex10). Origins measured with latex, in em from the nucleus's origin, in order:
    // each source text and where it starts.
    let cases: &[(&str, &[(&str, f64)])] = &[
        ("V_1^2", &[("1", 0.5833), ("2", 0.8056)]),
        ("f_1^2", &[("1", 0.4896), ("2", 0.5972)]),
        ("j^2", &[("2", 0.4691)]),
        // New Computer Modern gave c an italic correction of 0.025; cmmi10 has none
        ("cd", &[("d", 0.4328)]),
        (r"\Upsilon_3", &[("3", 0.7778)]),
        (r"\phi_1^2", &[("1", 0.5958), ("2", 0.5958)]),
        (r"\int_0^1 x", &[("0", 0.5556), ("1", 1.0), ("x", 1.6153)]),
        (r"\textstyle\int_0^1 x", &[("0", 0.4722), ("1", 0.6667), ("x", 1.2819)]),
        (r"\scriptstyle T_1^2", &[("1", 0.4723), ("2", 0.58)]),
        // with a subscript the nucleus counts w, not w + δ: what follows a narrow subscript
        // starts before the character's full advance
        (r"V_{1\!\!\!}y", &[("1", 0.5833), ("y", 0.6222)]),
        ("V_1y", &[("1", 0.5833), ("y", 1.0319)]),
        ("V^2y", &[("2", 0.8056), ("y", 1.2542)]),
        // amsmath's italic capital Greek (cmmi '000-'012) and the dotless i and j
        (r"\varGamma_1^2y", &[("2", 0.7542), ("1", 0.6153), ("y", 1.2028)]),
        (r"\varDelta_1^2y", &[("2", 0.8333), ("1", 0.8333), ("y", 1.2819)]),
        (r"\varTheta_1^2y", &[("2", 0.7906), ("1", 0.7628), ("y", 1.2392)]),
        (r"\varLambda_1^2y", &[("2", 0.6944), ("1", 0.6944), ("y", 1.1431)]),
        (r"\varXi_1^2y", &[("2", 0.8181), ("1", 0.7424), ("y", 1.2667)]),
        (r"\varPi_1^2y", &[("2", 0.9125), ("1", 0.8313), ("y", 1.3611)]),
        (r"\varSigma_1^2y", &[("2", 0.8375), ("1", 0.7799), ("y", 1.2861)]),
        (r"\varUpsilon_1^2y", &[("2", 0.7222), ("1", 0.5833), ("y", 1.1708)]),
        (r"\varPhi_1^2y", &[("2", 0.6667), ("1", 0.6667), ("y", 1.1153)]),
        (r"\varPsi_1^2y", &[("2", 0.7222), ("1", 0.6122), ("y", 1.1708)]),
        (r"\varOmega_1^2y", &[("2", 0.8226), ("1", 0.7724), ("y", 1.2712)]),
        (r"\imath_1^2y", &[("2", 0.3225), ("1", 0.3225), ("y", 0.7711)]),
        (r"\jmath_1^2y", &[("2", 0.384), ("1", 0.384), ("y", 0.8326)]),
    ];
    for (tex, want) in cases {
        let v = origins(tex);
        // one glyph for the nucleus and one for each script or following character
        assert_eq!(v.len(), want.len() + 1, "{tex}: {v:?}");
        for (src, x) in want.iter() {
            let got = v.iter().find(|(s, _)| s == src).map(|(_, x)| *x);
            assert!(got.is_some_and(|g| near(g, *x, 0.002)), "{tex}: {src} at {got:?}, latex {x}");
        }
    }
}

fn ink_width(tex: &str) -> f64 {
    let v = inks(tex);
    v.iter().map(|(_, i)| i[2]).fold(f64::MIN, f64::max) - v.iter().map(|(_, i)| i[0]).fold(f64::MAX, f64::min)
}

#[test]
fn text_is_one_box_set_in_text_mode() {
    // LaTeX's \text is an \hbox, one ordinary atom: inside, a comma is text punctuation
    // and spaces (its edges included) are word spaces; outside, math ignores spaces. Ink
    // widths measured with latex:
    for (tex, w) in [
        (r"1+\text{yes, no}", 4.610),
        (r"1+\text{yes,no}", 4.276),
        (r"\alpha \text{ yes} 1", 2.694),
        (r"\alpha \text{yes } 1", 2.694),
        (r"\text{kg} / 2", 1.949),
        (r"a \text{ and } b", 3.181),
        (r"\text{if $x>0$ then } y", 6.390),
    ] {
        let got = ink_width(tex);
        assert!(near(got, w, 0.003), "{tex}: {got}, latex {w}");
    }
}

#[test]
fn ellipses_are_three_punctuation_dots_in_an_inner_atom() {
    // LaTeX's \cdots and \ldots are \mathinner{\cdotp\cdotp\cdotp} (fontmath.ltx), and
    // amsmath's \dots picks between them by the next token and adds \, or \! (amsmath.sty).
    // Ink widths measured with latex:
    for (tex, w) in [
        (r"2\cdots k", 2.458),
        (r"2\ldots k", 2.458),
        (r"x+\dots+y", 4.644),
        (r"a_1,\dots,a_n", 4.149),
        (r"2\cdots,k", 3.069),
        (r"\int\dots\int", 3.220),
        (r"\left(a\cdots\right)", 2.607),
        (r"a=\dots=b", 4.737),
    ] {
        let got = ink_width(tex);
        assert!(near(got, w, 0.003), "{tex}: {got}, latex {w}");
    }
    // every dot is attributed to the command
    let v = inks(r"a\cdots b");
    assert_eq!(ink_of(&v, r"\cdots").len(), 3, "{v:?}");
    // amsmath's \dots looks at the next token as \mdots@@ does: centred dots (on the axis,
    // their centre about 0.25 em above the baseline) or baseline dots (about 0.05 em), as
    // latex sets them
    for (tex, centred) in [
        (r"a\dots\boldsymbol{+}b", true),
        (r"a\dots\boldsymbol{x}b", false),
        (r"a\dots\le b", true),
        (r"a\dots\neq b", false),
        (r"a\dots\bmod b", false),
        (r"a\dots\mathbin{x}b", false),
        (r"a\dots+b", true),
        (r"a\dots\implies b", true),
    ] {
        let v = inks(tex);
        let dots = ink_of(&v, r"\dots");
        assert_eq!(dots.len(), 3, "{tex}: {v:?}");
        let mid = dots.iter().map(|i| ((i[1] + i[3]) / 2.0).abs()).fold(0.0, f64::max);
        assert_eq!(mid > 0.15, centred, "{tex}: dots' centre {mid} em from the baseline");
    }
}

#[test]
fn long_arrows_are_joined_relations() {
    // fontmath.ltx builds each long arrow from two relations -3mu apart (\joinrel): \relbar
    // (a minus) or \Relbar (an equals sign) and the short arrow; amsmath's \iff and
    // \implies pad the double form with \;. Ink widths measured with latex:
    for (tex, w) in [
        (r"a\Longleftarrow b", 3.070),
        (r"p\longleftarrow q", 3.154),
        (r"k\iff 2", 3.891),
        (r"k\implies 2", 3.668),
    ] {
        let got = ink_width(tex);
        assert!(near(got, w, 0.003), "{tex}: {got}, latex {w}");
    }
    let v = inks(r"k\iff 2");
    assert_eq!(ink_of(&v, r"\iff").len(), 2, "{v:?}");
}

#[test]
fn fractions_take_the_null_delimiter_space() {
    // Rule 15e: a fraction sits between null delimiters, \nulldelimiterspace (1.2 pt) wide
    // in every style. Ink widths measured with latex:
    for (tex, w) in [(r"a\frac{b}{c}d", 1.677), (r"a\tfrac{3}{5}b", 1.542), (r"x^{\frac{1}{2}}y", 1.663)] {
        let got = ink_width(tex);
        assert!(near(got, w, 0.003), "{tex}: {got}, latex {w}");
    }
}

#[test]
fn script_glyphs_take_the_seven_and_five_point_widths() {
    // In scripts TeX loads cmr7, cmmi7 and cmsy7 (cmr5… one level down), wider in
    // proportion than the 10 pt fonts: an arrow, a relation, a digit or a parenthesis takes
    // that font's width, not its 10 pt glyph's scaled. Ink widths measured with latex:
    for (tex, w) in [
        (r"p_{1\to 2\to 3}", 3.287),
        // cmsy's advance for a glyph of another design, centred: the neighbours sit as in TeX
        (r"a\emptyset b", 1.404),
        (r"a\amalg b", 2.098),
        // \amalg (cmsy) and \coprod (cmex) are different characters
        (r"\textstyle a\coprod_{i} x", 2.626),
        (r"x^{\Im z}", 1.489),
        // the radical in a script is cmsy7's
        (r"x^{\sqrt{y}}", 1.630),
        // a large operator in a script is cmex7's (amsmath's <-8>cmex7)
        (r"x_{\sum_{i}a_i}", 2.491),
        (r"x^{\int_0^1 f}", 2.031),
        (r"x^{\bigoplus y}", 1.954),
        (r"x^{y^{\sum z}}", 2.003),
        (r"e^{-2k}", 1.840),
        (r"2^{n+1}", 1.889),
        (r"x^{a=b}", 1.920),
        (r"x^{|a|}", 1.350),
        (r"a^{2\cdot 3}", 1.485),
        (r"y_{2\cdots m}", 2.248),
        (r"e^{2^{-k}}", 1.694),
    ] {
        let got = ink_width(tex);
        assert!(near(got, w, 0.003), "{tex}: {got}, latex {w}");
    }
}

#[test]
fn operator_names_are_set_letter_by_letter_as_tex_sets_them() {
    // \operator@font is cmr: in scripts cmr7's letters, wider than cmr10's scaled; the
    // roman font's kerns between letters (rule 14); amsopn.sty's \liminf is lim\,inf. Ink
    // widths measured with latex:
    for (tex, w) in [
        (r"e^{\inf}", 1.366),
        (r"x_{\lim}", 1.623),
        (r"a_{\Pr}", 1.311),
        (r"\ker f", 2.027),
        (r"\limsup x", 3.722),
        (r"\liminf_{n} a_n", 3.895),
        // the roman kerns of each size: cmr10's (Palladion Text's), cmr7's, cmr5's
        (r"\operatorname{Tr} A", 1.882),
        (r"x_{y_{\ker}}", 1.833),
        (r"x_{y_{a\bmod b}}", 3.307),
        (r"\operatorname{lcm}(a,b)", 3.603),
    ] {
        let got = ink_width(tex);
        assert!(near(got, w, 0.003), "{tex}: {got}, latex {w}");
    }
    // \operatorname's letters are typed: each glyph is attributed to its own letter, a
    // named operator's to the command
    for (tex, want) in [(r"\operatorname{Hom} V", &["H", "o", "m", "V"][..]), (r"\operatorname{a b}", &["a", "b"]), (r"\sup t", &[r"\sup", r"\sup", r"\sup", "t"])] {
        let c = math(tex);
        let got: Vec<&str> = (0..c.items.len()).map(|i| source(tex, &c, i)).collect();
        assert_eq!(got, want, "{tex}");
    }
}

#[test]
fn math_spacing_in_scripts_takes_the_script_fonts_quad() {
    // 18 mu is the quad of the symbol font of the current size (The TeXbook, ch. 18):
    // cmsy7's is 1.170641 of its 7 pt, cmsy5's 1.472241 of its 5 pt. Automatic spacing and
    // \, \; \! and \joinrel's -3mu alike. Ink widths measured with latex:
    for (tex, w) in [
        (r"x^{\sin\theta}", 2.022),
        (r"e^{\log n}", 2.051),
        (r"x^{a\;b}", 1.534),
        (r"x^{a\!b}", 1.169),
        (r"x^{y^{a\,b}}", 1.765),
        (r"x^{y^{\sin\theta}}", 2.249),
        (r"y^{s\iff t}", 3.054),
        (r"x_{\liminf}", 2.735),
        (r"y^{s\longleftarrow t}", 2.426),
        (r"x^{\frac{\sin x}{2}}", 2.032),
    ] {
        let got = ink_width(tex);
        assert!(near(got, w, 0.003), "{tex}: {got}, latex {w}");
    }
}

#[test]
fn bmod_is_spaced_as_amsmath_defines_it() {
    // amsmath: \nonscript\mskip-\medmuskip\mkern5mu\mathbin{mod}\penalty900\mkern5mu
    // \nonscript\mskip-\medmuskip: 5 mu each side in every style. Ink widths measured
    // with latex:
    for (tex, w) in [
        (r"a \bmod b", 3.376),
        (r"x^{a \bmod b}", 3.280),
        (r"\bmod b", 2.355),
        (r"a\bmod b = c", 5.153),
        // between binary atoms \bmod is ordinary (rule 5), the + after it binary
        (r"x+\bmod+y", 5.505),
        // a + or - after an explicit space is binary when TeX's rules make it so
        (r"a\,+b", 2.293),
        (r"2\!-1", 1.925),
    ] {
        let got = ink_width(tex);
        assert!(near(got, w, 0.003), "{tex}: {got}, latex {w}");
    }
    // a character whose class is forced keeps its source
    for (tex, op) in [(r"a\,+b", "+"), (r"p\;-\;q", "-")] {
        let v = inks(tex);
        assert_eq!(ink_of(&v, op).len(), 1, "{tex}: {v:?}");
    }
}

fn ink_height(tex: &str) -> f64 {
    let v = inks(tex);
    v.iter().map(|(_, i)| i[3]).fold(f64::MIN, f64::max) - v.iter().map(|(_, i)| i[1]).fold(f64::MAX, f64::min)
}

#[test]
fn script_delimiters_try_the_text_size_before_large_variants() {
    // var_delimiter (tex.web 707-708) tries the small character at the current size, then
    // at text size, before cmex's chain: around a script fraction latex sets cmr10's
    // parenthesis (1 em, dvitype), centred on the script's axis; a small enough body keeps
    // cmr7's. Ink widths and heights measured with latex:
    for (tex, w, h) in [
        (r"x^{\left(\frac{a}{b}\right)}", 1.848, 1.119),
        (r"e^{\left[\frac{a}{b}\right]}", 1.484, 1.119),
        (r"x^{\left|\frac{a}{b}\right|}", 1.607, 1.119),
        (r"x^{\sqrt{\frac{a}{b}}}", 2.003, 1.119),
        (r"x^{\left(a\right)}", 1.520, 0.949),
    ] {
        let (gw, gh) = (ink_width(tex), ink_height(tex));
        assert!(near(gw, w, 0.01) && near(gh, h, 0.006), "{tex}: {gw} x {gh}, latex {w} x {h}");
    }
}

#[test]
fn the_big_family_keeps_the_text_size_in_scripts() {
    // amsmath measures \big and its kin in \hbox{$…$}, text style: in a script the
    // delimiter is the text size's (cmex10's 1.2 em for \big). Ink heights measured with
    // latex:
    for (tex, h) in [
        (r"x^{\bigl(a\bigr)}", 1.319),
        (r"x^{\Bigl(a\Bigr)}", 1.919),
        (r"x_{y^{\bigl[a\bigr]}}", 1.516),
        (r"x^{\biggl\{a\biggr\}}", 2.519),
    ] {
        let got = ink_height(tex);
        assert!(near(got, h, 0.01), "{tex}: {got}, latex {h}");
    }
}

#[test]
fn an_operator_before_an_inner_atom_takes_a_thin_space() {
    // Appendix G's spacing table: Op followed by Inner is a thin space (not in scripts).
    // Typst sees \left…\right as an opening delimiter and puts nothing after an operator.
    // Ink widths measured with latex:
    for (tex, w) in [(r"\sum\left(x\right)", 2.805), (r"\lim\left(x\right)", 2.772)] {
        let got = ink_width(tex);
        assert!(near(got, w, 0.003), "{tex}: {got}, latex {w}");
    }
}

#[test]
fn every_symbol_takes_its_tfm_width_at_each_size() {
    // Every command and character LaTeX sets from cmr, cmmi or cmsy (tests/command-slots.tsv,
    // gen/gen_command_slots.py) reaches the glyph Palladion Math corrected for its position:
    // one glyph, attributed to it, with the TFM's advance at 10 pt and in both script sizes.
    let rows: Vec<Vec<&str>> =
        include_str!("command-slots.tsv").lines().filter(|l| !l.starts_with('#')).map(|l| l.split('\t').collect()).collect();
    assert!(rows.len() > 200, "{} rows", rows.len());
    let mut cases = Vec::new();
    for r in &rows {
        let key = r[0];
        for (k, (pre, post, size)) in [("", "", 1.0), ("x^{", "}", 0.7), ("x^{y^{", "}}", 0.5)].into_iter().enumerate() {
            if let Ok(want) = r[3 + k].parse::<f64>() {
                cases.push((format!("{pre}{key}{post}"), pre.len(), key.len(), want / 1000.0 * size));
            }
        }
    }
    let reqs: Vec<Request> = cases.iter().map(|(tex, ..)| Request::Math(tex.as_str())).collect();
    let b = typeset_batch(&reqs);
    let mut bad = Vec::new();
    for ((tex, at, len, want), res) in cases.iter().zip(&b.results) {
        let Ok(Output::Content(c)) = res else {
            bad.push(format!("{tex}: {res:?}"));
            continue;
        };
        let mine: Vec<f64> =
            c.items.iter().filter(|i| i.source == (*at as u32, (at + len) as u32)).map(|i| f64::from(i.advance)).collect();
        if mine.len() != 1 || !near(mine[0], *want, 0.0015) {
            bad.push(format!("{tex}: {mine:?}, TFM {want:.4}"));
        }
    }
    assert!(bad.is_empty(), "{} of {}:\n{}", bad.len(), cases.len(), bad.join("\n"));
}

#[test]
fn commands_with_characters_of_their_own_take_their_width_and_class() {
    // #467: LaTeX sets these as msam10's and msbm10's own characters (CHARWD from tftopl),
    // where the library drew another command's glyph; each is one item of that width, and
    // attributed to the command; a relation is spaced as one (a\cmd b is a thick space, 5/18 em, wider on each side
    // than a\mathord{\cmd}b) as the ordinary \varnothing and \hslash are not.
    let cases = [
        (r"\nleqq", 0.777781, true),
        (r"\ngeqq", 0.777781, true),
        (r"\nleqslant", 0.777781, true),
        (r"\ngeqslant", 0.777781, true),
        (r"\nsubseteqq", 0.777781, true),
        (r"\nsupseteqq", 0.777781, true),
        (r"\varsubsetneq", 0.777781, true),
        (r"\varsupsetneq", 0.777781, true),
        (r"\varsubsetneqq", 0.777781, true),
        (r"\varsupsetneqq", 0.777781, true),
        (r"\preccurlyeq", 0.777781, true),
        (r"\succcurlyeq", 0.777781, true),
        (r"\smallsmile", 0.777781, true),
        (r"\varpropto", 0.777781, true),
        (r"\thicksim", 0.777781, true),
        (r"\thickapprox", 0.777781, true),
        (r"\varnothing", 0.777781, false),
        (r"\hslash", 0.54028, false),
    ];
    let mut bad = Vec::new();
    for (cmd, wd, rel) in cases {
        let c = math(cmd);
        let advances: Vec<f32> = c.items.iter().map(|i| i.advance).collect();
        if advances.len() != 1 || !close(advances[0], wd, 1e-3) {
            bad.push(format!("{cmd}: advances {advances:?}, CHARWD {wd}"));
        }
        if c.items.iter().any(|i| i.source != (0, cmd.len() as u32)) {
            bad.push(format!("{cmd}: not attributed to the command"));
        }
        let spaced = width(&format!("a{cmd} b")) - width(&format!("a\\mathord{{{cmd}}} b"));
        let want = if rel { 2.0 * 5.0 / 18.0 } else { 0.0 };
        if !close(spaced, want, 0.01) {
            bad.push(format!("{cmd}: spaced {spaced}, TeX {want}"));
        }
    }
    assert!(bad.is_empty(), "{}", bad.join("\n"));
}

#[test]
fn math_accents_keep_texs_size_and_their_provenance() {
    // LaTeX's \hat, \vec, ... are cmr's and cmmi's characters, which no larger size follows:
    // over a wide base the accent is the one over a letter. Every glyph is attributed.
    for (accent, wide) in [(r"\hat{x}", r"\hat{xyz}"), (r"\tilde{x}", r"\tilde{xyz}"), (r"\vec{x}", r"\vec{AB}"),
                           (r"\check{x}", r"\check{xyz}"), (r"\breve{x}", r"\breve{xyz}")] {
        let mark = |tex: &str| {
            let b = typeset_batch(&[Request::Math(tex)]);
            let Ok(Output::Content(c)) = &b.results[0] else { panic!("{tex}") };
            assert!(c.items.iter().all(|i| i.node != NONE), "{tex}: an item is unattributed");
            let i = c.items.iter().find(|i| i.source.0 == 0).unwrap_or_else(|| panic!("{tex}: no accent"));
            b.outlines[i.outline as usize].clone()
        };
        let (narrow, broad) = (mark(accent), mark(wide));
        assert_eq!((narrow.font, narrow.glyph), (broad.font, broad.glyph), "{wide}");
    }
    for tex in [r"\widehat{ab}", r"\widetilde{abcde}", r"\biggl/ x", r"\Diamond", r"\varnothing"] {
        assert!(math(tex).items.iter().all(|i| i.node != NONE), "{tex}: an item is unattributed");
    }
}

#[test]
fn a_scripted_bar_is_an_ordinary_atom() {
    // TeX's | and \| are ordinary atoms, scripted or not; Typst would take a bar as a fence
    // and space it as one. Origins measured with latex:
    for (tex, xs) in [
        (r"|x|^2", &[0.0, 0.2778, 0.8493, 1.1271][..]),
        (r"\vert x\vert", &[0.0, 0.2778, 0.8493]),
        (r"\|v\|^2", &[0.0, 0.5, 1.0206, 1.5206]),
    ] {
        let got: Vec<f64> = origins(tex).iter().map(|(_, x)| *x).collect();
        assert!(got.len() == xs.len() && got.iter().zip(xs).all(|(g, x)| near(*g, *x, 0.002)), "{tex}: {got:?}, latex {xs:?}");
    }
}

#[test]
fn a_typed_asterisk_is_cmsys_operator_in_texs_class() {
    // fontmath.ltx: `*` is cmsy '003, a binary operator that rule 5 makes ordinary at a list's
    // ends and after another operator. Origins measured with latex; each `*` keeps its source.
    for (tex, xs) in [(r"*a*b*", &[0.0, 0.5, 1.2508, 1.973, 2.4022][..]), (r"a+*b", &[0.0, 0.7508, 1.7508, 2.2508]), (r"p=*q", &[0.0, 0.7809, 1.8364, 2.3365])] {
        let o = origins(tex);
        let got: Vec<f64> = o.iter().map(|(_, x)| *x).collect();
        assert!(got.len() == xs.len() && got.iter().zip(xs).all(|(g, x)| near(*g, *x, 0.002)), "{tex}: {got:?}, latex {xs:?}");
        assert_eq!(o.iter().filter(|(s, _)| s == "*").count(), tex.matches('*').count(), "{tex}: {o:?}");
    }
}

#[test]
fn style_commands_set_the_style_of_what_follows() {
    // \displaystyle, \textstyle, \scriptstyle and \scriptscriptstyle select the style the
    // rest of the group is spaced in, math units included. Ink widths measured with latex:
    for (tex, w) in [
        (r"\scriptscriptstyle p\;q", 0.848),
        (r"\scriptstyle m\bmod n", 3.111),
        (r"k^{\textstyle a\,b}", 1.607),
        (r"x^{\displaystyle a+b}", 2.708),
    ] {
        let got = ink_width(tex);
        assert!(near(got, w, 0.003), "{tex}: {got}, latex {w}");
    }
}

#[test]
fn environments_keep_the_text_size_in_scripts() {
    // amsmath sets an environment's cells in \hbox{$…$} with \textstyle (\displaystyle for
    // the aligned family), so in a script or a text-style context a matrix keeps the text
    // size, struts included, and its cells' contents are spaced in their own style. Ink
    // widths and heights measured with latex:
    for (tex, w, h) in [
        (r"x^{\begin{matrix}a&b\end{matrix}}", 2.486, 1.173),
        (r"e^{\begin{aligned}a&=b\end{aligned}}", 2.697, 1.173),
        (r"\frac{\begin{matrix}a&b\end{matrix}}{2}", 1.958, 2.130),
        (r"\textstyle\begin{matrix}a\\b\end{matrix}", 0.458, 1.653),
        (r"\begin{matrix}\frac{a\,b}{2}\end{matrix}", 0.922, 1.224),
    ] {
        let (gw, gh) = (ink_width(tex), ink_height(tex));
        assert!(near(gw, w, 0.003) && near(gh, h, 0.003), "{tex}: {gw} x {gh}, latex {w} x {h}");
    }
}

#[test]
fn matrix_rows_carry_the_array_strut() {
    // amsmath's matrices are arrays: each row at least \@arstrut (8.4 pt up, 3.6 pt down)
    // and rows abut, so delimiters take TeX's sizes. Ink heights measured with latex:
    for (tex, h) in [
        (r"\max\begin{Bmatrix}u\end{Bmatrix}", 1.199),
        (r"\left[\begin{matrix}a\\b\\c\\d\end{matrix}\right]", 4.798),
        (r"\begin{pmatrix}a\\b\\c\\d\\e\\f\end{pmatrix}", 7.198),
    ] {
        let got = ink_height(tex);
        assert!(near(got, h, 0.004), "{tex}: {got}, latex {h}");
    }
}

#[test]
fn circ_is_cmsys_ring() {
    // \circ is cmsy10's ring (CHARWD 0.5, CHARHT 0.444446, CHARDP -0.055554), a binary
    // operator: latex draws a\circ b 1.848 em wide, the ring's ink [0.055, 0.056, 0.444,
    // 0.444] from its origin, so it is as wide as a+b with a 0.5 em operator.
    let v = inks(r"a\circ b");
    let r = ink_of(&v, r"\circ")[0];
    assert!(near(r[3] - r[1], 0.3889, 0.002) && near(r[1], 0.0556, 0.002), "{r:?}");
    let plus = 0.7778; // cmr10 '+' CHARWD
    assert!(near(width(r"a\circ b") as f64, width("a+b") as f64 - plus + 0.5, 0.003), "medium spaces kept");
    // In a superscript it is cmsy7's ring (CHARWD 0.58532, CHARHT 0.46528, CHARDP
    // -0.03472 at 7 pt): latex 90^\circ puts it at [1.012, 0.438, 1.313, 0.738].
    let v = inks(r"90^\circ");
    let r = ink_of(&v, r"\circ")[0];
    assert!(near(r[2] - r[0], 0.3014, 0.002) && near(r[3], 0.738, 0.003), "{r:?}");
}

#[test]
fn left_right_delimiters_come_in_texs_sizes() {
    // TeX takes the first of the small delimiter (1.0 em), cmex10's chain (1.2, 1.8, 2.4,
    // 3.0 em) and its extensible recipe (3.6 em, then 0.6 em steps) that covers
    // max(0.901 * 2δ, 2δ - 0.5em). latex: 1.8 around a/b, 2.4 around a two-level fraction,
    // 3.6 around a three-level one (New Computer Modern's in-between sizes gave 1.795 and
    // 2.09 for the first two).
    let delim = |tex: &str, src: &str| {
        let v = inks(tex);
        let d = ink_of(&v, src);
        assert!(!d.is_empty(), "{tex}: {v:?}");
        let (lo, hi) = d.iter().fold((f64::MAX, f64::MIN), |(l, h), i| (l.min(i[1]), h.max(i[3])));
        hi - lo
    };
    let one = r"\frac{a}{b}";
    let two = r"\frac{\frac{a}{b}}{\frac{c}{d}}";
    let three = r"\frac{\frac{\frac{a}{b}}{c}}{\frac{d}{\frac{e}{f}}}";
    for (body, size) in [(one, 1.8), (two, 2.4), (three, 3.6)] {
        let h = delim(&format!(r"\left({body}\right)"), "(");
        assert!(near(h, size, 0.01), "{body}: {h}");
        let h = delim(&format!(r"\left\{{{body}\right\}}"), r"\{");
        assert!(near(h, size, 0.01), "brace {body}: {h}");
    }
    // Past about 5 em the second bound, 2δ - \delimitershortfall (5 pt), decides, for
    // \left and for amsmath's fenced environments alike. latex: five aligned rows in
    // \left(..\right) take 7.2 em parentheses (0.901 * 2δ alone allows 6.6), and six cases
    // rows an 8.4 em brace (7.8 by the first bound).
    let h = delim(r"\left(\begin{aligned}1\\2\\3\\4\\5\end{aligned}\right)", "(");
    assert!(near(h, 7.2, 0.01), "{h}");
    let cases = r"\begin{cases}1&a\\2&b\\3&c\\4&d\\5&e\\6&f\end{cases}";
    let h = delim(cases, cases);
    assert!(near(h, 8.4, 0.01), "{h}");
    // `|` is cmsy10's (1.0 em), then whole repeats of cmex10's 0.6 em rule ('014), whose
    // ink overhangs its box (-0.621 to 0.021 em): six repeats ink 3.642 em, as latex's do
    let h = delim(&format!(r"\left|{three}\right."), "|");
    assert!(near(h, 3.642, 0.01), "{h}");
    // ⟨ has no extensible recipe: its largest size, 3.0 em
    let h = delim(&format!(r"\left\langle{three}\right."), r"\langle");
    assert!(near(h, 3.0, 0.01), "{h}");
}

#[test]
fn synthesized_marks_name_their_commands() {
    for (tex, cmd) in [
        (r"1 \over 2", r"1 \over 2"),
        (r"\big( x \bigr)", "("),
        (r"\xrightarrow[b]{a}", r"\xrightarrow[b]{a}"),
        (r"\ket{\psi}", r"\ket{\psi}"),
    ] {
        let c = math(tex);
        assert!(c.items.iter().all(|i| i.node != NONE), "{tex}");
        assert!((0..c.items.len()).any(|i| source(tex, &c, i) == cmd), "{tex}");
    }
}

// --- Hardening (FD15): every malformed string returns, the library keeps serving.

#[test]
fn malformed_strings_fail_cleanly() {
    let strings: Vec<String> = MALFORMED
        .lines()
        .map(|l| serde_json::from_str::<serde_json::Value>(l).unwrap()["tex"].as_str().unwrap().to_string())
        .collect();
    assert_eq!(strings.len(), 100);
    let b = typeset_batch(&strings.iter().map(|s| Request::Math(s)).collect::<Vec<_>>());
    for (s, r) in strings.iter().zip(&b.results) {
        if let Err(e) = r {
            assert_ne!(e.kind, ErrorKind::Internal, "{:?}: {}", &s[..s.len().min(60)], e.message);
            assert!(!e.message.is_empty());
        }
    }
    let limited = b.results.iter().filter(|r| matches!(r, Err(e) if e.kind == ErrorKind::Limit)).count();
    assert!(limited >= 10, "{limited} strings hit a limit");
    assert_eq!(math(r"x^2 + y^2 = z^2").items.len(), 8);
}

// --- Layout: S2 section 8's two cases, lengths in em (S2's pt / 10).

const PARA: &str = "The derivative measures how fast a quantity changes: zoom in far enough on a smooth \
                    curve and it looks like a straight line whose slope is the derivative.";
const EQ: &str = r"f'(x) = \lim_{h \to 0} \frac{f(x+h) - f(x)}{h}";

fn text(t: &str) -> Leaf<'_> {
    Leaf::Text(TextRequest { text: t, ..Default::default() })
}

fn layout(nodes: Vec<LayoutNode>) -> Vec<LayoutBox> {
    match typeset_batch(&[Request::Layout(nodes)]).results.into_iter().next().unwrap() {
        Ok(Output::Layout(b)) => b,
        other => panic!("{other:?}"),
    }
}

fn flex(width: f32) -> Vec<LayoutBox> {
    let root = format!(
        "display: flex; flex-direction: row; flex-wrap: wrap; gap: 0.8em 1.2em; align-items: flex-start; width: {width}em"
    );
    layout(vec![
        LayoutNode { parent: None, style: &root, leaf: None, ..Default::default() },
        LayoutNode { parent: Some(0), style: "", leaf: Some(text("Definition")), ..Default::default() },
        LayoutNode { parent: Some(0), style: "", leaf: Some(Leaf::Math(EQ)), ..Default::default() },
        LayoutNode { parent: Some(0), style: "flex-grow: 1; flex-shrink: 1; flex-basis: 16em", leaf: Some(text(PARA)), ..Default::default() },
    ])
}

#[test]
fn flex_row_wraps_and_remeasures() {
    let wide = flex(48.0);

    let narrow = flex(24.0);

    // at 48em all three share a line; at 24em the paragraph moves to the next line
    assert!(close(wide[3].top, wide[1].top, 1e-4) && close(wide[2].top, wide[1].top, 1e-4));
    assert!(narrow[3].top > narrow[1].top + narrow[2].height.max(narrow[1].height) - 1e-3);
    // ... where it fills the line and is set again at that width
    assert!(close(narrow[3].width, 24.0, 1e-4) && close(narrow[3].left, 0.0, 1e-4));
    let set_width = |b: &LayoutBox| b.content.as_ref().unwrap().width;
    assert!(set_width(&wide[3]) > 24.0 && set_width(&narrow[3]) <= 24.0);
    for b in [&wide, &narrow] {
        for leaf in &b[1..] {
            assert!(leaf.baseline.is_finite() && leaf.content.is_some());
            let c = leaf.content.as_ref().unwrap();
            assert!(c.width <= leaf.width + 1e-3, "content fits its box");
        }
        assert!(close(b[0].baseline, b[1].top + b[1].baseline - b[0].top, 1e-4), "a container's first baseline");
    }
}

fn grid(width: f32) -> Vec<LayoutBox> {
    let root = format!(
        "display: grid; grid-template-areas: \"title title\" \"eq note\" \"eq caption\"; \
         grid-template-columns: auto 1fr; gap: 0.8em 1.6em; width: {width}em"
    );
    layout(vec![
        LayoutNode { parent: None, style: &root, leaf: None, ..Default::default() },
        LayoutNode {
            parent: Some(0),
            style: "grid-area: title",
            leaf: Some(Leaf::Text(TextRequest { text: "The derivative as a limit", weight: 700, ..Default::default() })),
            ..Default::default()
        },
        LayoutNode { parent: Some(0), style: "grid-area: eq", leaf: Some(Leaf::Math(EQ)), ..Default::default() },
        LayoutNode { parent: Some(0), style: "grid-area: note", leaf: Some(text(PARA)), ..Default::default() },
        LayoutNode { parent: Some(0), style: "grid-area: caption", leaf: Some(Leaf::Math(r"h \to 0")), ..Default::default() },
    ])
}

#[test]
fn grid_named_areas_place_and_rewrap() {
    for width in [48.0, 24.0] {
        let b = grid(width);

        let (title, eq, note, cap) = (&b[1], &b[2], &b[3], &b[4]);
        // the title spans both columns; the equation spans the two rows beside note and
        // caption, which stack in the second column
        assert!(close(title.left, 0.0, 1e-4) && close(title.width, width, 1e-3), "{title:?}");
        assert!(close(eq.top, note.top, 1e-4));
        assert!(close(note.left, cap.left, 1e-4) && note.left > eq.left + eq.width);
        assert!(close(cap.top, note.top + note.height + 0.8, 1e-3));
        assert!(close(eq.top + eq.height, cap.top + cap.height, 1e-3), "the equation's area spans both rows");
        for leaf in &b[1..] {
            assert!(leaf.baseline.is_finite());
        }
    }
    // at 24em the note re-wraps narrower and taller
    let (w, n) = (grid(48.0), grid(24.0));
    assert!(n[3].width < w[3].width && n[3].height > w[3].height);
}

#[test]
fn invalid_layouts_are_errors() {
    for nodes in [
        vec![LayoutNode { parent: Some(0), style: "", leaf: None, ..Default::default() }],
        vec![
            LayoutNode { parent: None, style: "display: flex", leaf: None, ..Default::default() },
            LayoutNode { parent: Some(0), style: "width: 10px", leaf: Some(text("x")), ..Default::default() },
        ],
        vec![
            LayoutNode { parent: None, style: "", leaf: None, ..Default::default() },
            LayoutNode { parent: Some(2), style: "", leaf: None, ..Default::default() },
            LayoutNode { parent: Some(0), style: "", leaf: None, ..Default::default() },
        ],
    ] {
        let r = typeset_batch(&[Request::Layout(nodes)]).results.into_iter().next().unwrap();
        assert!(matches!(r, Err(ref e) if e.kind == ErrorKind::Invalid), "{r:?}");
    }
}

// --- Fix round 1: provenance picks the right node, limits, hidden layout subtrees.

/// Byte range of the `n`-th (0-based) occurrence of `needle` in `tex`.
fn nth(tex: &str, needle: &str, n: usize) -> (u32, u32) {
    let at = tex.match_indices(needle).nth(n).unwrap_or_else(|| panic!("{needle} #{n} in {tex}")).0;
    (at as u32, (at + needle.len()) as u32)
}

fn sources(tex: &str) -> Vec<(bool, (u32, u32))> {
    math(tex).items.iter().map(|i| (i.rule, i.source)).collect()
}

#[test]
fn synthesized_marks_point_at_their_own_source() {
    // fraction bar -> its \frac (the second one, not the first)
    let tex = r"\frac{1}{2} + \frac{a}{b}";
    let rules: Vec<_> = sources(tex).into_iter().filter(|s| s.0).map(|s| s.1).collect();
    assert_eq!(rules, vec![nth(tex, r"\frac{1}{2}", 0), nth(tex, r"\frac{a}{b}", 0)]);

    // radical sign and vinculum -> \sqrt, the index -> its own character
    let tex = r"\sqrt[3]{x} + \sqrt{y}";
    let c = math(tex);
    let first = nth(tex, r"\sqrt[3]{x}", 0);
    let second = nth(tex, r"\sqrt{y}", 0);
    assert_eq!(c.items.iter().filter(|i| i.source == first).count(), 2, "sign and bar of the first root");
    assert_eq!(c.items.iter().filter(|i| i.source == second).count(), 2, "sign and bar of the second root");
    assert!(c.items.iter().any(|i| i.source == nth(tex, "3", 0)));

    // stretched delimiters -> the delimiter of \left, \middle and \right, not an equal
    // character elsewhere in the equation
    let tex = r"\left( (a) \middle| |b| \right)";
    let got = sources(tex);
    let want = [
        (nth(tex, r"\left(", 0).0 + 5, nth(tex, r"\left(", 0).1),
        (nth(tex, r"\middle|", 0).0 + 7, nth(tex, r"\middle|", 0).1),
        (nth(tex, r"\right)", 0).0 + 6, nth(tex, r"\right)", 0).1),
    ];
    for w in want {
        assert_eq!(got.iter().filter(|s| s.1 == w).count(), 1, "{w:?} in {got:?}");
    }
    assert_eq!(got.len(), 9, "( ( a ) | | b | )");

    // matrix and cases delimiters -> their environment; the entries -> themselves
    let tex = r"x + \begin{pmatrix} a \\ b \end{pmatrix}";
    let env = (nth(tex, r"\begin{pmatrix}", 0).0, tex.len() as u32);
    let got = sources(tex);
    assert_eq!(got.len(), 6, "x + ( a b ): {got:?}");
    assert_eq!((got[2].1, got[5].1), (env, env), "the parentheses: {got:?}");
    let inner = |(s, e): (u32, u32)| (s + 1, e - 1);
    assert_eq!((got[3].1, got[4].1), (inner(nth(tex, " a ", 0)), inner(nth(tex, " b ", 0))));
    let tex = r"\begin{cases} 1 & x \end{cases}";
    let got = sources(tex);
    assert_eq!(got.len(), 3, "{{ 1 x: {got:?}");
    assert_eq!(got[0].1, (0, tex.len() as u32), "the brace");
    assert_eq!((got[1].1, got[2].1), (nth(tex, "1", 0), nth(tex, "x", 0)));
    // \binom's parentheses -> \binom; brace pieces -> \overbrace / \underbrace
    for (tex, cmd, n) in [
        (r"(n) \binom{n}{k}", r"\binom{n}{k}", 2),
        (r"\overbrace{x+y}^{n}", r"\overbrace{x+y}", 1),
        (r"\underbrace{a}_{b}", r"\underbrace{a}", 1),
    ] {
        let want = nth(tex, cmd, 0);
        assert!(sources(tex).iter().filter(|s| s.1 == want).count() >= n, "{tex}: {:?}", sources(tex));
    }
}

#[test]
fn macro_expansion_keeps_each_token_in_place() {
    // \sw swaps its arguments: the drawn b comes from {b}, the drawn a from {a}, and the
    // final a is the source's last character, not an earlier a.
    let tex = r"\newcommand{\sw}[2]{#2#1}\sw{a}{b}+a";
    let got: Vec<_> = sources(tex).into_iter().map(|s| s.1).collect();
    let a = nth(tex, "{a}", 0);
    let b = nth(tex, "{b}", 0);
    let plus = nth(tex, "+", 0);
    let last = (tex.len() as u32 - 1, tex.len() as u32);
    assert_eq!(got, vec![(b.0 + 1, b.1 - 1), (a.0 + 1, a.1 - 1), plus, last]);
}

#[test]
fn deep_trees_and_expansions_hit_limits() {
    let long = |unit: &str, n: usize| format!("x{}", unit.repeat(n));
    // under the 64 KiB source limit, past the tree-depth limit (1,200)
    let attach_by_macro = format!(
        r"\newcommand{{\a}}{{^b^b^b^b^b^b^b^b^b^b}}\newcommand{{\c}}{{\a\a\a\a\a\a\a\a\a\a}}x{}",
        r"\c".repeat(100)
    );
    for tex in [long("^a", 1_000), long("_a", 1_000), long("'", 3_000), long("^{a}", 1_000), attach_by_macro] {
        assert!(tex.len() < palladion_typeset::MAX_SOURCE_BYTES);
        let r = typeset_batch(&[Request::Math(&tex)]).results.into_iter().next().unwrap();
        assert!(matches!(r, Err(ref e) if e.kind == ErrorKind::Limit), "{}…: {r:?}", &tex[..12]);
    }
    // an exponential macro is stopped by the budget before its expansion is built
    let mut tex = String::from(r"\newcommand{\q}[1]{#1#1#1#1}");
    tex += &r"\q{".repeat(30);
    tex += "x";
    tex += &"}".repeat(30);
    let t = std::time::Instant::now();
    let r = typeset_batch(&[Request::Math(&tex)]).results.into_iter().next().unwrap();
    assert!(matches!(r, Err(ref e) if e.kind == ErrorKind::Limit), "{r:?}");
    assert!(t.elapsed().as_secs() < 10);
    // a moderate chain still typesets
    assert!(typeset_batch(&[Request::Math(&long("'", 50))]).results[0].is_ok());
}

#[test]
fn malformed_known_commands_are_conversion_errors() {
    let status = |tex: &str| typeset_batch(&[Request::Math(tex)]).results.into_iter().next().unwrap();
    // rejected by the converter: a command missing what it cannot do without
    for tex in [r"\label", r"\includegraphics", r"\begin{}x\end{}"] {
        assert!(matches!(status(tex), Err(ref e) if e.kind == ErrorKind::Convert), "{tex}: {:?}", status(tex));
    }
    // found by tests/fuzz: these panicked, and the message named nothing the author wrote
    for (tex, named) in [
        (r"\newcommand{\end{matrix}}{y} z", r"\newcommand, or its kin"),
        (r"\newcommand{\end{matrix}}{\newcommand{\a}{\a}\a}", r"\newcommand, or its kin"),
        (r"\newcommand{R}{\mathbb{R}} x", r"without a \name"),
        (r"\newenvironment{\end{matrix}}{y}{z}", r"\newenvironment without"),
        (r"x^\over", r"\over"),
        (r"a{x}^ \over y", r"\over"),
        (r"a & ^\limits", r"\limits"),
        (r"\_^\atop", r"\atop"),
    ] {
        let e = status(tex).err().unwrap_or_else(|| panic!("{tex} was set"));
        assert_eq!(e.kind, ErrorKind::Convert, "{tex}: {}", e.message);
        assert!(e.message.replace(r"\\", r"\").contains(named), "{tex}: {}", e.message);
    }
    assert!(status(r"\newcommand{\R}{\mathbb{R}}\sum\limits^2 x \in \R").is_ok());
    assert!(status(r"x^{a \over b}").is_ok() && status(r"x^2 \over y").is_ok());
    // tolerated: a color command with nothing to color draws nothing, as LaTeX does
    for tex in [r"\color", r"\textcolor"] {
        assert!(matches!(status(tex), Ok(Output::Content(ref c)) if c.items.is_empty()), "{tex}: {:?}", status(tex));
    }
    // tolerated by the converter, refused by the layout engine with its own message
    for tex in [r"\frac", r"\sqrt", r"\operatorname"] {
        assert!(matches!(status(tex), Err(ref e) if e.kind == ErrorKind::Compile), "{tex}: {:?}", status(tex));
    }
}

#[test]
fn a_mark_built_from_reordered_macro_arguments_has_an_unknown_range() {
    // \fr builds \frac{#2}{#1}: the fraction's tokens are out of source order, so the
    // fraction (and its bar) has no honest range; its pieces keep their own.
    let tex = r"\newcommand{\fr}[2]{\frac{#2}{#1}}\fr{a}{b}";
    let c = math(tex);
    let bar = c.items.iter().find(|i| i.rule).expect("a fraction bar");
    assert_ne!(bar.node, NONE, "the bar still names its node");
    assert_eq!(bar.source, (NONE, NONE));
    assert_eq!(c.syntax[bar.node as usize].kind, "ItemCmd");
    let glyphs: Vec<_> = c.items.iter().filter(|i| !i.rule).map(|i| i.source).collect();
    let (a, b) = (nth(tex, "{a}", 0), nth(tex, "{b}", 0));
    assert_eq!(glyphs, vec![(b.0 + 1, b.1 - 1), (a.0 + 1, a.1 - 1)], "numerator b, denominator a");
    assert_eq!((c.syntax[0].start, c.syntax[0].end), (0, tex.len() as u32), "the root spans the source");
}

#[test]
fn layout_depth_is_bounded() {
    let deep: Vec<LayoutNode> = (0..200)
        .map(|i| LayoutNode { parent: if i == 0 { None } else { Some(i - 1) }, style: "", leaf: None, ..Default::default() })
        .collect();
    let r = typeset_batch(&[Request::Layout(deep)]).results.into_iter().next().unwrap();
    assert!(matches!(r, Err(ref e) if e.kind == ErrorKind::Limit), "{r:?}");
    let ok: Vec<LayoutNode> = (0..40)
        .map(|i| LayoutNode { parent: if i == 0 { None } else { Some(i - 1) }, style: "", leaf: None, ..Default::default() })
        .collect();
    assert!(typeset_batch(&[Request::Layout(ok)]).results[0].is_ok());
}

#[test]
fn hidden_subtrees_draw_nothing() {
    let b = layout(vec![
        LayoutNode { parent: None, style: "display: flex", leaf: None, ..Default::default() },
        LayoutNode { parent: Some(0), style: "display: none", leaf: None, ..Default::default() },
        LayoutNode { parent: Some(1), style: "", leaf: Some(text("hidden")), ..Default::default() },
        LayoutNode { parent: Some(0), style: "display: none", leaf: Some(Leaf::Math("x")), ..Default::default() },
        LayoutNode { parent: Some(0), style: "margin: 0em 0em 0em -0.5em", leaf: Some(text("shown")), ..Default::default() },
    ]);
    for i in [1, 2, 3] {
        assert!(b[i].content.is_none() && b[i].baseline.is_nan(), "node {i}: {:?}", b[i]);
    }
    assert!(b[4].content.is_some());
    assert!(close(b[4].left, -0.5, 1e-4), "negative em margin: {}", b[4].left);
    assert!(close(b[0].baseline, b[4].baseline + b[4].top, 1e-4), "baseline from the visible child");
}

/// The PostScript name of the font each glyph item of a one-request batch is drawn from.
fn fonts_of(req: Request) -> Vec<String> {
    let b = typeset_batch(&[req]);
    let Ok(Output::Content(c)) = &b.results[0] else { panic!("{:?}", b.results[0]) };
    c.items.iter().filter(|it| !it.rule).map(|it| b.outlines[it.outline as usize].font.as_deref().unwrap().to_string()).collect()
}

fn text_req(t: &str) -> TextRequest<'_> {
    TextRequest { text: t, ..Default::default() }
}

#[test]
fn text_is_set_in_palladion_text() {
    // the default family of text, and its bold and italic
    assert!(fonts_of(Request::Text(text_req("Area = 1/2"))).iter().all(|f| f == "PalladionText-Regular"));
    assert!(fonts_of(Request::Text(TextRequest { weight: 700, ..text_req("Bold") })).iter().all(|f| f == "PalladionText-Bold"));
    assert!(fonts_of(Request::Text(TextRequest { italic: true, ..text_req("Italic") })).iter().all(|f| f == "PalladionText-Italic"));
    assert!(
        fonts_of(Request::Text(TextRequest { weight: 700, italic: true, ..text_req("Both") }))
            .iter()
            .all(|f| f == "PalladionText-BoldItalic")
    );
    // text inside an equation: Computer Modern's text fonts, as LaTeX's OT1 sets it (a run
    // set from their TFM metrics); the mathematics around it: the math face
    let tex = r"x \text{if } y \textrm{a} \textbf{b} \textit{c}";
    let c = math(tex);
    let fonts = fonts_of(Request::Math(tex));
    let by_source: Vec<(&str, &str)> = (0..c.items.len()).map(|i| (source(tex, &c, i), fonts[i].as_str())).collect();
    assert_eq!(
        by_source,
        [
            ("x", "PalladionMath-Regular"),
            ("i", "CMR10"),
            ("f", "CMR10"),
            ("y", "PalladionMath-Regular"),
            ("a", "CMR10"),
            ("b", "CMBX10"),
            ("c", "CMTI10"),
        ]
    );
    // the only families: naming another one is an invalid request
    let b = typeset_batch(&[Request::Text(TextRequest { family: Some("New Computer Modern"), ..text_req("x") })]);
    assert!(matches!(&b.results[0], Err(e) if e.kind == ErrorKind::Invalid), "{:?}", b.results[0]);
    assert!(fonts_of(Request::Text(TextRequest { family: Some("Palladion Math"), ..text_req("x") })).iter().all(|f| f == "PalladionMath-Regular"));
    // the renamed face does not answer to Latin Modern's name (GUST's renaming request)
    let b = typeset_batch(&[Request::Text(TextRequest { family: Some("Latin Modern Roman"), ..text_req("x") })]);
    assert!(matches!(&b.results[0], Err(e) if e.kind == ErrorKind::Invalid), "{:?}", b.results[0]);
}

#[test]
fn noto_serif_is_a_family_of_its_own_four_faces() {
    // Noto Serif, the face Manim's Text draws in the owner's render image: Debian's four
    // faces, chosen by weight and slant as fontconfig chooses among them there (the
    // nearest weight: 500 is the regular, 600 the bold)
    let noto = |weight: u16, italic: bool, t: &'static str| {
        fonts_of(Request::Text(TextRequest { family: Some("Noto Serif"), weight, italic, ..text_req(t) }))
    };
    for (weight, italic, face) in [
        (0, false, "NotoSerif-Regular"),
        (100, false, "NotoSerif-Regular"),
        (500, false, "NotoSerif-Regular"),
        (600, false, "NotoSerif-Bold"),
        (700, false, "NotoSerif-Bold"),
        (900, false, "NotoSerif-Bold"),
        (400, true, "NotoSerif-Italic"),
        (700, true, "NotoSerif-BoldItalic"),
    ] {
        let got = noto(weight, italic, "Area = 1/2, \u{0436}");
        assert!(got.iter().all(|f| f == face), "{weight} {italic}: {got:?}");
    }
    // a character it lacks is borrowed (the minus sign, from Noto Sans)
    let minus = noto(400, false, "a\u{2212}b");
    assert_eq!((minus[0].as_str(), minus[2].as_str()), ("NotoSerif-Regular", "NotoSerif-Regular"), "{minus:?}");
    assert_eq!(minus[1], "NotoSans-Regular");
    // ... and one no linked face has is still an error
    let b = typeset_batch(&[Request::Text(TextRequest { family: Some("Noto Serif"), ..text_req("a \u{4e2d}") })]);
    assert!(matches!(&b.results[0], Err(e) if e.kind == ErrorKind::Glyph), "{:?}", b.results[0]);
    // the family answers to its name in any case, as Typst matches families
    assert!(fonts_of(Request::Text(TextRequest { family: Some("noto serif"), ..text_req("x") })).iter().all(|f| f == "NotoSerif-Regular"));
    // its word space is the face's own (260 thousandths of an em; Palladion Text's is 333)
    let width = |family: &'static str, t: &'static str| {
        let b = typeset_batch(&[Request::Text(TextRequest { family: Some(family), ..text_req(t) })]);
        let Ok(Output::Content(c)) = &b.results[0] else { panic!("{:?}", b.results[0]) };
        c.width
    };
    assert!((width("Noto Serif", "a a") - width("Noto Serif", "aa") - 0.260).abs() < 1e-4);
    assert!((width("Palladion Text", "a a") - width("Palladion Text", "aa") - 0.333).abs() < 1e-3);
}

/// Noto Serif text sets its glyphs where Manim CE 0.20.1 does with ManimPango 0.7.0 (what
/// the owner's production has rendered with since 2026-10-01; 0.6.1 rounded every advance to a
/// whole pixel of Pango's raster): each glyph's origin, in em from the first glyph's, read from
/// the owner's renders' `media/texts` SVGs at Pango's size for the text's font size (font_size
/// / 4.8 pt, rounded to Pango units, at 96 dpi).
#[test]
fn noto_serif_sets_glyphs_where_manim_with_manimpango_0_7_does() {
    let cases: &[(&str, bool, &[f32])] = &[
        ("discount at real rate 2.08%", false, &[0.00000, 0.61398, 0.93402, 1.38507, 1.87710, 2.45403, 3.08897, 3.73391, 4.34586, 4.90887, 5.52082, 5.99189, 6.52691, 7.08991, 7.65995, 8.11101, 8.67401, 9.02596, 9.82098, 10.37994, 10.62994, 11.18889, 11.74784]),  // font_size 26
        ("× 697,917 trades a day", false, &[0.00000, 0.81906, 1.37808, 1.93709, 2.49611, 2.74611, 3.30512, 3.86414, 4.68320, 5.03516, 5.48619, 6.04922, 6.66323, 7.19827, 7.90934, 8.73242, 9.34643, 9.88950]),  // font_size 28
        ("the central limit theorem", true, &[0.00000, 0.40500, 1.07203, 1.90301, 2.43000, 3.00094, 3.66797, 4.07297, 4.57594, 5.17488, 5.78695, 6.13898, 6.49102, 7.47703, 7.82906, 8.49410, 8.89910, 9.56613, 10.13707, 10.75008, 11.27309, 11.84402]),  // font_size 30
        ("What tells them apart?", false, &[0.00000, 1.04708, 1.68210, 2.24514, 2.85709, 3.20909, 3.74411, 4.05412, 4.36413, 5.07514, 5.42713, 6.06215, 6.59717, 7.80215, 8.36519, 8.97922, 9.54226, 10.01327, 10.36526]),  // font_size 34
        ("ETF leg:      +$1.10", false, &[0.00000, 0.62304, 1.23607, 2.08613, 2.39616, 2.93118, 3.46917, 5.31517, 5.87412, 6.43307, 6.99202, 7.24202, 7.80097]),  // font_size 26
        ("escape speed: 99,304 km/s", false, &[0.00000, 0.53503, 0.98606, 1.47803, 2.04106, 2.65507, 3.45015, 3.90118, 4.51519, 5.05023, 5.58526, 6.19927, 6.74535, 7.30437, 7.86339, 8.11339, 8.67240, 9.23142, 10.05048, 10.63548, 11.58049, 11.86853]),  // font_size 28
    ];
    for (text, bold, want) in cases {
        let req = TextRequest { family: Some("Noto Serif"), weight: if *bold { 700 } else { 400 }, ..text_req(text) };
        let b = typeset_batch(&[Request::Text(req)]);
        let Ok(Output::Content(c)) = &b.results[0] else { panic!("{text}: {:?}", b.results[0]) };
        let got: Vec<f32> = c.items.iter().map(|it| it.transform[4] - c.items[0].transform[4]).collect();
        assert_eq!(got.len(), want.len(), "{text}: {got:?}");
        let worst = got.iter().zip(want.iter()).map(|(g, w)| (g - w).abs()).fold(0.0f32, f32::max);
        assert!(worst < 1.5e-3, "{text}: worst {worst} em\n got {got:?}\nwant {want:?}");
        assert!(c.items.iter().all(|it| it.transform[5] == c.items[0].transform[5]), "{text}: one baseline");
    }
}

/// The lines of a text in Noto Serif are as far apart as Manim's `Text` puts them at its
/// default line spacing, (1 + 0.3) * 3.6 / 4.8 = 0.975 em baseline to baseline, in every
/// weight; Palladion Text keeps its own (its cap height and the document's 0.3 em leading).
#[test]
fn noto_serif_lines_are_manims_distance_apart() {
    let baselines = |family: &'static str, weight: u16| {
        let b = typeset_batch(&[Request::Text(TextRequest { family: Some(family), weight, ..text_req("first\nsecond\nthird") })]);
        let Ok(Output::Content(c)) = &b.results[0] else { panic!("{:?}", b.results[0]) };
        let mut ys: Vec<f32> = c.items.iter().map(|it| it.transform[5]).collect();
        ys.dedup();
        ys
    };
    for weight in [400, 700] {
        let ys = baselines("Noto Serif", weight);
        assert_eq!(ys.len(), 3, "{ys:?}");
        assert!(ys.windows(2).all(|w| (w[0] - w[1] - 0.975).abs() < 1e-4), "{weight}: {ys:?}");
    }
    let ys = baselines("Palladion Text", 400);
    assert!(ys.windows(2).all(|w| (w[0] - w[1] - 0.983).abs() < 1e-4), "{ys:?}");
    // a line drawn wholly from a face Noto Serif borrows from (a minus sign) is as far below
    let b = typeset_batch(&[Request::Text(TextRequest { family: Some("Noto Serif"), ..text_req("A\n\u{2212}") })]);
    let Ok(Output::Content(c)) = &b.results[0] else { panic!("{:?}", b.results[0]) };
    assert_eq!(c.items.len(), 2);
    assert!((c.items[0].transform[5] - c.items[1].transform[5] - 0.975).abs() < 1e-4, "{:?}", c.items);
}

/// Every family that isn't a LaTeX one takes what it lacks from the same faces in the same order, in the
/// weight and slant of the text where they have it.
#[test]
fn text_borrows_from_one_list_of_faces() {
    let faces = |family: &'static str, weight: u16, italic: bool, t: &'static str| {
        fonts_of(Request::Text(TextRequest { family: Some(family), weight, italic, ..text_req(t) }))
    };
    let (sans, bold, mono, mono_bold) = ("NotoSans-Regular", "NotoSans-Bold", "NotoSansMono-Regular", "NotoSansMono-Bold");
    let (symbols, math) = ("NotoSansSymbols2-Regular", "NotoSansMath-Regular");
    for (family, own) in [("Noto Serif", "NotoSerif"), ("serif", "NotoSerif"), ("Noto Sans", "NotoSans"), ("sans-serif", "NotoSans")] {
        let own_face = |style: &str| format!("{own}-{style}");
        // ≠ is a character of its own, not = with a stroke over it; so is ⇏
        let got = faces(family, 400, false, "a\u{2212}\u{2192}\u{2260}\u{21cf}\u{221a}\u{2211}\u{2713}\u{26a0}\u{2460}");
        let want = [&own_face("Regular"), sans, math, math, math, math, math, symbols, symbols, "PalladionMath-Regular"];
        assert_eq!(got, want, "{family}");
        // the maths face has one weight, so bold text takes its operators from the bold of the monospace
        let got = faces(family, 700, false, "a\u{2212}\u{2192}\u{2260}\u{221a}\u{2211}");
        assert_eq!(got, [&own_face("Bold"), bold, math, mono_bold, mono_bold, math], "{family}");
        // Noto Sans's italics draw the hyphen for a minus sign
        assert_eq!(faces(family, 400, true, "a\u{2212}"), [&own_face("Italic"), mono], "{family}");
        assert_eq!(faces(family, 700, true, "a\u{2212}"), [&own_face("BoldItalic"), mono_bold], "{family}");
    }
    // the monospace has most of them itself, and no italic
    assert!(faces("monospace", 400, false, "a\u{2212}\u{2192}\u{2260}\u{221a}\u{2500}").iter().all(|f| f == mono));
    assert!(faces("Noto Sans Mono", 700, true, "a\u{2260}").iter().all(|f| f == mono_bold));
    // a cell is a cell
    let b = typeset_batch(&[Request::Text(TextRequest { family: Some("monospace"), ..text_req("iW.\u{2192}") })]);
    let Ok(Output::Content(c)) = &b.results[0] else { panic!("{:?}", b.results[0]) };
    let at: Vec<f32> = c.items.iter().map(|i| i.transform[4]).collect();
    assert_eq!(at.len(), 4);
    assert!((c.width - 2.4).abs() < 1e-4, "{}", c.width);
    // an operator the monospace lacks is drawn whole from the maths face, not put together in the monospace
    assert_eq!(faces("sans-serif", 700, false, "a\u{2224}\u{2284}"), [bold, math, mono_bold]);
    // a character no face has is an error, also where every face of the list leaves out one of the others
    let b = typeset_batch(&[Request::Text(TextRequest { family: Some("serif"), ..text_req("\u{1ce}\u{2260} \u{4e2d}") })]);
    assert!(matches!(&b.results[0], Err(e) if e.kind == ErrorKind::Glyph), "{:?}", b.results[0]);
    // a name with no face is an error that lists those there are
    let b = typeset_batch(&[Request::Text(TextRequest { family: Some("Arial"), ..text_req("a") })]);
    let Err(e) = &b.results[0] else { panic!("Arial is not linked") };
    assert!(e.kind == ErrorKind::Invalid && e.message.contains("Noto Sans Mono"), "{}", e.message);
}

#[test]
fn the_latex_faces_never_draw_from_noto_serif() {
    // Palladion Text, \text{} and equations are set against a book of the two LaTeX faces
    // alone, as before Noto Serif was linked: an error stays an error, for a character
    // only Noto Serif has (Cyrillic), and a cluster whose base the text face has and whose
    // mark only the math face has (x with a combining overline: Typst's fallback takes a
    // cluster from one face, picked by its first character)
    for req in [
        Request::Text(text_req("\u{0436}")),
        Request::Math("\\text{\u{0436}}"),
        Request::Math("\u{0436}"),
        Request::Text(text_req("x\u{0305}")),
        Request::Math("\\text{x\u{0305}}"),
    ] {
        let b = typeset_batch(&[req.clone()]);
        assert!(matches!(&b.results[0], Err(e) if e.kind == ErrorKind::Glyph), "{req:?}: {:?}", b.results[0]);
    }
    // a superscript digit is decomposed in the text face (its base raised), as before;
    // Noto Serif draws its own glyph, as Pango does
    assert_eq!(glyph_ids(Request::Text(text_req("x\u{00b2}"))), glyph_ids(Request::Text(text_req("x2"))));
    let noto = |t: &'static str| Request::Text(TextRequest { family: Some("Noto Serif"), ..text_req(t) });
    assert_ne!(glyph_ids(noto("x\u{00b2}")), glyph_ids(noto("x2")));
    assert_eq!(glyph_ids(noto("H\u{2082}O")).len(), 3);
}

/// Computer Modern's text kerns, as fonts/make_palladion_text.py wrote them into the four
/// Palladion Text faces (from cmr10, cmbx10, cmti10, cmbxti10 through tftopl).
const KERNS: &str = include_str!("../fonts/PalladionText-kerns.tsv");

#[test]
fn palladion_text_kerns_exactly_as_computer_modern() {
    // Every pair of the TFM programs is kerned by its value, except exactly the two of
    // OT1 '040 (the stroke \l and \L overlay on l and L, which has no glyph of its own:
    // Latin Modern's precomposed ł and Ł keep their own advances), and no other pair of
    // letters, digits and TeX's punctuation and quotes is kerned at all (Latin Modern's own
    // kerns, e.g. e-V, are gone). Ligatures (ff, fi, fl) are one glyph and not pairs.
    for style in ["Regular", "Bold", "Italic", "BoldItalic"] {
        let mut omitted: Vec<(&str, &str)> = KERNS
            .lines()
            .filter_map(|l| l.strip_prefix("#omitted\t"))
            .map(|l| l.split('\t').collect::<Vec<_>>())
            .filter(|f| f[0] == style)
            .map(|f| (f[1], f[2]))
            .collect();
        omitted.sort();
        assert_eq!(omitted, [("040", "114"), ("040", "154")], "{style}: only '040 before L and l is left out");
    }
    let mut table: std::collections::HashMap<(&str, String, String), f32> = Default::default();
    for line in KERNS.lines().filter(|l| !l.starts_with('#')) {
        let f: Vec<&str> = line.split('\t').collect();
        table.insert((f[0], f[1].to_string(), f[2].to_string()), f[3].parse::<f32>().unwrap() / 1000.0);
    }
    let mut chars: Vec<String> = ('A'..='Z').chain('a'..='z').chain('0'..='9').map(String::from).collect();
    chars.extend(".,;:!?()[]-/\u{2018}\u{2019}\u{201c}\u{201d}".chars().map(String::from));
    chars.push("ff".into());
    for (style, weight, italic, pairs) in [("Regular", 400, false, 179), ("Bold", 700, false, 179), ("Italic", 400, true, 178), ("BoldItalic", 700, true, 178)] {
        assert_eq!(table.keys().filter(|k| k.0 == style).count(), pairs, "{style}");
        fn req(t: &str, weight: u16, italic: bool) -> Request<'_> {
            Request::Text(TextRequest { text: t, weight, italic, ..Default::default() })
        }
        let texts: Vec<String> = chars.iter().flat_map(|a| chars.iter().map(move |b| format!("{a}{b}"))).collect();
        let alone = typeset_batch(&chars.iter().map(|c| req(c, weight, italic)).collect::<Vec<_>>());
        let pairs = typeset_batch(&texts.iter().map(|t| req(t, weight, italic)).collect::<Vec<_>>());
        let (mut kerned, mut seen) = (0, 0);
        for (k, (a, b)) in chars.iter().flat_map(|a| chars.iter().map(move |b| (a, b))).enumerate() {
            let Ok(Output::Content(c)) = &pairs.results[k] else { panic!("{a}{b}") };
            let Ok(Output::Content(l)) = &alone.results[chars.iter().position(|c| c == a).unwrap()] else { panic!("{a}") };
            let glyph = |b: &Batch, c: &Content, i: usize| b.outlines[c.items[i].outline as usize].glyph;
            if c.items.len() != 2 || glyph(&pairs, c, 0) != glyph(&alone, l, 0) {
                assert!(["ff", "fi", "fl"].iter().any(|lig| format!("{a}{b}").contains(lig)), "{style} {a}{b}: {} glyphs", c.items.len());
                continue;
            }
            assert!(b2f(&pairs, k, 0).starts_with("PalladionText-"), "{style} {a}{b}");
            let kern = c.items[1].transform[4] - c.items[0].transform[4] - l.items[0].advance;
            let want = table.get(&(style, a.clone(), b.clone())).copied().unwrap_or(0.0);
            assert!(close(kern, want, 1e-4), "{style} {a}{b}: kern {kern}, Computer Modern {want}");
            seen += usize::from(want != 0.0);
            kerned += usize::from(kern.abs() > 1e-4);
        }
        assert_eq!((kerned, seen), (pairs_in(&table, style), pairs_in(&table, style)), "{style}: every pair seen");
    }
}

#[test]
fn palladion_text_names_no_latin_modern() {
    // GUST's licence asks that a derived font be renamed: outside the copyright (0) and
    // licence (13, 14) notices, no name record of the committed text faces names its
    // source, on either platform.
    for style in ["Regular", "Bold", "Italic", "BoldItalic"] {
        let path = format!("{}/fonts/PalladionText-{style}.otf", crate_dir());
        let bytes = std::fs::read(&path).unwrap();
        let face = ttf_parser::Face::parse(&bytes, 0).unwrap();
        let mut checked = 0;
        for name in face.names() {
            if matches!(name.name_id, 0 | 13 | 14) {
                continue;
            }
            // Mac Roman records are ASCII here; ttf-parser decodes only Unicode ones
            let text = name.to_string().unwrap_or_else(|| String::from_utf8_lossy(name.name).into_owned());
            for source in ["LM Roman", "LMRoman", "Latin Modern"] {
                assert!(!text.contains(source), "{style}: name {} is {text:?}", name.name_id);
            }
            checked += 1;
        }
        assert!(checked >= 10, "{style}: {checked} records");
    }
}

#[test]
fn palladion_math_names_no_new_computer_modern() {
    // The same for the math face: outside the copyright (0) and trademark (7) notices, no
    // name record names its source.
    let path = format!("{}/fonts/PalladionMath-Regular.otf", crate_dir());
    let bytes = std::fs::read(&path).unwrap();
    let face = ttf_parser::Face::parse(&bytes, 0).unwrap();
    let mut checked = 0;
    for name in face.names() {
        if matches!(name.name_id, 0 | 7) {
            continue;
        }
        let text = name.to_string().unwrap_or_else(|| String::from_utf8_lossy(name.name).into_owned());
        for source in ["New Computer Modern", "NewComputerModern", "NewCM", "Computer Modern"] {
            assert!(!text.contains(source), "name {} is {text:?}", name.name_id);
        }
        checked += 1;
    }
    assert!(checked >= 8, "{checked} records");
}

fn pairs_in(table: &std::collections::HashMap<(&str, String, String), f32>, style: &str) -> usize {
    table.keys().filter(|k| k.0 == style).count()
}

/// The PostScript name of item `i` of result `k`.
fn b2f(b: &Batch, k: usize, i: usize) -> String {
    let Ok(Output::Content(c)) = &b.results[k] else { panic!() };
    b.outlines[c.items[i].outline as usize].font.as_deref().unwrap_or("").to_string()
}

#[test]
fn a_character_no_linked_face_has_is_an_error() {
    for req in [Request::Text(text_req("a \u{4e2d} b \u{0436}")), Request::Math("x = \\text{a \u{4e2d} b \u{0436}}")] {
        let b = typeset_batch(&[req.clone()]);
        let Err(e) = &b.results[0] else { panic!("{req:?}: {:?}", b.results[0]) };
        assert_eq!(e.kind, ErrorKind::Glyph);
        assert!(e.message.contains("U+0436") && e.message.contains("U+4E2D"), "{}", e.message);
    }
    // a character the text face lacks and the math face has comes from the math face
    // (Latin Modern Roman has the Greek capitals, not the small letters)
    let fonts = fonts_of(Request::Math("\\text{\u{03a9}\u{03b1}}"));
    assert_eq!(fonts, ["PalladionText-Regular", "PalladionMath-Regular"]);
}

/// The glyph ids a one-request batch draws, in item order.
fn glyph_ids(req: Request) -> Vec<Option<u16>> {
    let b = typeset_batch(&[req]);
    let Ok(Output::Content(c)) = &b.results[0] else { panic!("{:?}", b.results[0]) };
    c.items.iter().map(|it| b.outlines[it.outline as usize].glyph).collect()
}

#[test]
fn text_mode_quotes_and_dashes_are_texs_ligatures() {
    // `\text{}` draws the characters cmr10's ligature program makes: ‘ ’ “ ” – — at their
    // OT1 codes
    for (tex, codes) in [
        (r"\text{it's}", &[0o151, 0o164, 0o047, 0o163][..]),
        (r"\text{``quoted''}", &[0o134, 0o161, 0o165, 0o157, 0o164, 0o145, 0o144, 0o042]),
        (r"\text{`x'}", &[0o140, 0o170, 0o047]),
        (r"\text{a--b---c}", &[0o141, 0o173, 0o142, 0o174, 0o143]),
    ] {
        let want: Vec<Option<u16>> = codes.iter().map(|&c| Some(c)).collect();
        assert_eq!(glyph_ids(Request::Math(tex)), want, "{tex}");
    }
    // `''` is one character, and its source is both apostrophes
    let tex = r"x \text{a ''}";
    let c = math(tex);
    assert_eq!(c.items.len(), 3);
    assert_eq!(source(tex, &c, 2), "''");
    assert_eq!(c.syntax[c.items[2].node as usize].kind, "TokenApostrophe");
    // mitex nests a quote pair after a letter as primes of two attachments; the pair's
    // node still nests in its parent, and so does every other node with a known range
    for tex in [r"\text{a''}", r"\text{a ``b'' c}", r"\text{it's ``x''}", "x''"] {
        let c = math(tex);
        for (i, n) in c.syntax.iter().enumerate().skip(1) {
            let p = &c.syntax[n.parent as usize];
            if n.start != NONE && p.start != NONE {
                assert!(p.start <= n.start && n.end <= p.end, "{tex}: node {i} {n:?} outside its parent {p:?}");
            }
        }
        if tex.contains("text") {
            let pair = c.syntax.iter().find(|n| n.kind == "TokenApostrophe" && &tex[n.start as usize..n.end as usize] == "''");
            assert!(pair.is_some(), "{tex}: {:?}", c.syntax);
        }
    }
}

/// The exact bounds of a placed outline, independently through kurbo's `BezPath`.
fn kurbo_bounds(p: &palladion_typeset::Path, m: [f32; 6]) -> kurbo::Rect {
    use kurbo::Shape;
    let mut bp = kurbo::BezPath::new();
    let pt = |i: usize| kurbo::Point::new(f64::from(p.points[2 * i]), f64::from(p.points[2 * i + 1]));
    let mut k = 0;
    for &v in &p.verbs {
        match v {
            0 => { bp.move_to(pt(k)); k += 1; }
            1 => { bp.line_to(pt(k)); k += 1; }
            2 => { bp.quad_to(pt(k), pt(k + 1)); k += 2; }
            3 => { bp.curve_to(pt(k), pt(k + 1), pt(k + 2)); k += 3; }
            _ => bp.close_path(),
        }
    }
    (kurbo::Affine::new(m.map(f64::from)) * bp).bounding_box()
}

#[test]
fn ink_is_the_exact_extent_of_the_drawn_outlines() {
    for req in [Request::Math("O"), Request::Math(r"\mathcal{O} + F"), Request::Text(text_req("O"))] {
        let b = typeset_batch(&[req.clone()]);
        let Ok(Output::Content(c)) = &b.results[0] else { panic!("{req:?}") };
        let r = c
            .items
            .iter()
            .map(|it| kurbo_bounds(&b.outlines[it.outline as usize].path, it.transform))
            .reduce(|a, b| a.union(b))
            .unwrap();
        let want = [r.x0, r.y0, r.x1, r.y1];
        for (got, want) in c.ink.iter().zip(want) {
            assert!((f64::from(*got) - want).abs() < 1e-5, "{req:?}: ink {:?}, exact {want:?}", c.ink);
        }
    }
}

#[test]
fn glyph_advances_are_shaped() {
    // Latin Modern kerns A–V (as cmr10 does); a glyph's advance is the shaped one, the
    // distance to the next glyph's origin in its run, not the font's nominal advance
    let kerned = math(r"\text{AV}");
    let plain = math(r"\text{AA}");
    let adv = |c: &Content, i: usize| c.items[i].advance;
    let x = |c: &Content, i: usize| c.items[i].transform[4];
    assert!(close(adv(&kerned, 0), x(&kerned, 1) - x(&kerned, 0), 1e-5), "{:?}", kerned.items);
    assert!(close(adv(&plain, 0), 0.75, 1e-4), "nominal A: {}", adv(&plain, 0));
    assert!(close(adv(&kerned, 0), 0.75 - 0.111, 2e-3), "kerned A: {}", adv(&kerned, 0));
    // scripts scale it; rules have none
    let s = math(r"x^{\text{AA}}");
    assert!(close(s.items[1].advance, s.items[2].transform[4] - s.items[1].transform[4], 1e-5));
    assert!(s.items[1].advance < 0.75 && s.items[1].advance > 0.5);
    let f = math(r"\frac{1}{2}");
    assert!(f.items.iter().filter(|i| i.rule).all(|i| i.advance == 0.0));
    assert!(f.items.iter().filter(|i| !i.rule).all(|i| i.advance > 0.0));
}

#[test]
fn unitless_zero_is_a_length_only_where_css_takes_one() {
    let b = layout(vec![
        LayoutNode { parent: None, style: "display: grid; grid-template-columns: minmax(0, 1fr) 4em; padding: 0 2em", leaf: None, ..Default::default() },
        LayoutNode { parent: Some(0), style: "grid-row: 1; grid-column: 2 / 3; margin: 0", leaf: Some(text("x")), ..Default::default() },
    ]);
    assert!(close(b[1].left, 2.0 + b[0].width - 4.0 - 4.0, 1e-3), "{:?}", b[1]);
    // a flex factor of 0 stays a number
    let f = layout(vec![
        LayoutNode { parent: None, style: "display: flex; width: 20em", leaf: None, ..Default::default() },
        LayoutNode { parent: Some(0), style: "flex-grow: 0; flex-basis: 0", leaf: Some(text("x")), ..Default::default() },
        LayoutNode { parent: Some(0), style: "flex-grow: 1", leaf: Some(text("y")), ..Default::default() },
    ]);
    assert!(f[1].width < 2.0 && f[2].width > 15.0, "{f:?}");
}

#[test]
fn a_zero_percentage_stays_a_percentage() {
    let b = layout(vec![
        LayoutNode { parent: None, style: "display: flex; width: 20em; padding: 0% 2em", leaf: None, ..Default::default() },
        LayoutNode { parent: Some(0), style: "width: 0%; flex-shrink: 0", leaf: None, ..Default::default() },
        LayoutNode { parent: Some(0), style: "width: 50%; flex-shrink: 0", leaf: None, ..Default::default() },
    ]);
    assert!(close(b[1].left, 2.0, 1e-3) && close(b[1].width, 0.0, 1e-3), "{b:?}");
    assert!(close(b[2].left, 2.0, 1e-3) && close(b[2].width, 8.0, 1e-3), "{b:?}");
}

// --- Layout, version 5: a leaf set at its own size (`scale`) and a sized box that states
// its first baseline (`baseline`). Every string here was written for these checks.

const SCALE_EQ: &str = r"\int_0^{1} \frac{x^{2}\,dx}{\sqrt{1+x^{3}}} = \frac{2}{3}\left(\sqrt{2}-1\right)";
const SCALE_PARA: &str = "Seven quiet lanterns drift above the harbour while the tide turns slowly toward \
                          the shore, and a gull counts them twice before it sleeps.";

fn node<'a>(parent: Option<usize>, style: &'a str, leaf: Option<Leaf<'a>>) -> LayoutNode<'a> {
    LayoutNode { parent, style, leaf, ..Default::default() }
}

fn scaled<'a>(parent: usize, style: &'a str, leaf: Leaf<'a>, s: f32) -> LayoutNode<'a> {
    LayoutNode { scale: Some(s), ..node(Some(parent), style, Some(leaf)) }
}

fn sized(parent: usize, style: &str, baseline: Option<f32>) -> LayoutNode<'_> {
    LayoutNode { baseline, ..node(Some(parent), style, None) }
}

/// Every number of a content as bits, with each item's identity and what it draws:
/// equal vectors are bit-identical contents (Content's own == would let 0.0 equal -0.0).
/// A glyph is its outline's index in the batch's table; a rule, whose outline is its
/// request's own, is its path.
fn bits(c: &Content, outlines: &[Outline]) -> Vec<u64> {
    let mut v: Vec<u64> = [c.width, c.height, c.depth].iter().chain(&c.ink).map(|x| u64::from(x.to_bits())).collect();
    for it in &c.items {
        if it.rule {
            let p = &outlines[it.outline as usize].path;
            v.extend(p.verbs.iter().map(|&x| u64::from(x)).chain(p.points.iter().map(|x| u64::from(x.to_bits()))));
        } else {
            v.push(u64::from(it.outline));
        }
        v.extend([u64::from(it.rule), u64::from(it.rgba), u64::from(it.node)]);
        v.extend([u64::from(it.source.0), u64::from(it.source.1), u64::from(it.advance.to_bits())]);
        v.extend(it.transform.iter().map(|x| u64::from(x.to_bits())));
    }
    v
}

/// What Y6 states a leaf at scale `s` is: its content set alone, with every length
/// multiplied by `s` in f32.
fn times(c: &Content, s: f32) -> Content {
    let mut c = c.clone();
    for v in [&mut c.width, &mut c.height, &mut c.depth].into_iter().chain(&mut c.ink) {
        *v *= s;
    }
    for it in &mut c.items {
        it.advance *= s;
        for v in &mut it.transform {
            *v *= s;
        }
    }
    c
}

/// A layout and standalone requests in one batch, so that glyph outlines compare; with
/// the batch's outline table.
fn layout_and(nodes: Vec<LayoutNode>, alone: Vec<Request>) -> (Vec<LayoutBox>, Vec<Content>, Vec<Outline>) {
    let mut reqs = vec![Request::Layout(nodes)];
    reqs.extend(alone);
    let batch = typeset_batch(&reqs);
    let mut it = batch.results.into_iter();
    let Some(Ok(Output::Layout(b))) = it.next() else { panic!("the layout failed") };
    let rest = it.map(|r| match r {
        Ok(Output::Content(c)) => c,
        other => panic!("{other:?}"),
    });
    (b, rest.collect(), batch.outlines)
}

#[test]
fn a_scaled_math_leaf_is_its_content_alone_magnified() {
    for s in [1.3f32, 2.0, 0.55] {
        let (b, alone, o) = layout_and(
            vec![node(None, "display: flex; align-items: flex-start", None), scaled(0, "padding: 0.25em", Leaf::Math(SCALE_EQ), s)],
            vec![Request::Math(SCALE_EQ)],
        );
        let c = b[1].content.as_ref().unwrap();
        assert_eq!(bits(c, &o), bits(&times(&alone[0], s), &o), "scale {s}");
        assert_eq!(c.syntax, alone[0].syntax);
        // the box holds the magnified content, and its padding stays in tree em
        assert!(close(b[1].width, c.width + 0.5, 1e-4) && close(b[1].height, c.height + c.depth + 0.5, 1e-4), "{:?}", b[1]);
        assert!(close(b[1].content_left, b[1].left + 0.25, 1e-6));
        assert_eq!(b[1].baseline.to_bits(), (0.25 + c.height).to_bits());
    }
}

#[test]
fn a_scaled_text_leaf_wraps_at_its_width_in_its_own_em() {
    for s in [1.3f32, 0.7] {
        // the content box is 11 em of the tree, 11 / s em of the leaf's own
        let wrap = 11.0f32 / s;
        let (b, alone, o) = layout_and(
            vec![node(None, "display: flex; align-items: flex-start", None), scaled(0, "width: 13em; padding: 0em 1em", text(SCALE_PARA), s)],
            vec![
                Request::Text(TextRequest { text: SCALE_PARA, wrap: Some(wrap), ..Default::default() }),
                Request::Text(text_req(SCALE_PARA)),
            ],
        );
        let c = b[1].content.as_ref().unwrap();
        assert_eq!(bits(c, &o), bits(&times(&alone[0], s), &o), "scale {s}");
        assert!(c.width <= 11.0 + 1e-4, "it wraps inside its content box: {}", c.width);
        assert!(c.depth > alone[1].depth * s + 1.0, "it wraps to several lines");
        assert!(close(b[1].height, c.height + c.depth, 1e-4), "its auto height holds it: {:?}", b[1]);
    }
}

#[test]
fn a_row_of_two_sizes_aligns_on_baselines_and_rewraps() {
    // a large heading, a mid-size equation and a small paragraph that fills the rest
    let (b, alone, o) = layout_and(
        vec![
            node(None, "display: flex; flex-direction: row; align-items: baseline; gap: 1em; width: 30em", None),
            scaled(0, "", text("Harbour"), 2.0),
            scaled(0, "", Leaf::Math(r"n_{k+1} = 2\,n_k"), 1.5),
            scaled(0, "flex-grow: 1; flex-basis: 0em", text(SCALE_PARA), 0.8),
        ],
        vec![Request::Text(text_req("Harbour")), Request::Math(r"n_{k+1} = 2\,n_k")],
    );
    let line = |i: usize| b[i].top + b[i].baseline;
    assert!(close(line(1), line(2), 1e-4) && close(line(1), line(3), 1e-4), "{b:?}");
    assert!(close(b[0].baseline, line(1) - b[0].top, 1e-4), "the row's first baseline");
    assert_eq!(bits(b[1].content.as_ref().unwrap(), &o), bits(&times(&alone[0], 2.0), &o));
    assert_eq!(bits(b[2].content.as_ref().unwrap(), &o), bits(&times(&alone[1], 1.5), &o));
    // the paragraph took the width left over and wrapped at it, in its own em
    let p = &b[3];
    let c = p.content.as_ref().unwrap();
    assert!(close(p.left + p.width, 30.0, 1e-3), "{p:?}");
    assert!(c.width <= p.width + 1e-4 && c.depth > 1.0, "{c:?}");
    let (_, again, _) = layout_and(
        vec![node(None, "", None)],
        vec![Request::Text(TextRequest { text: SCALE_PARA, wrap: Some(p.width / 0.8), ..Default::default() })],
    );
    assert_eq!(c.width.to_bits(), (again[0].width * 0.8).to_bits());
    assert_eq!(c.depth.to_bits(), (again[0].depth * 0.8).to_bits());
}

#[test]
fn a_sized_box_states_its_first_baseline() {
    // flex: a padded box whose baseline sits 1.25 em below its border box's top, a text
    // leaf, and a box whose baseline lies above it
    let b = layout(vec![
        node(None, "display: flex; align-items: baseline; gap: 0.5em", None),
        sized(0, "width: 2em; height: 3em; padding: 0.5em", Some(1.25)),
        node(Some(0), "", Some(text("Ruler"))),
        sized(0, "width: 1em; height: 1em", Some(-0.25)),
    ]);
    assert_eq!(b[1].baseline, 1.25);
    assert_eq!(b[3].baseline, -0.25);
    assert!(b[1].content.is_none() && b[3].content.is_none());
    let line = |i: usize| b[i].top + b[i].baseline;
    assert!(close(line(1), line(2), 1e-4) && close(line(3), line(2), 1e-4), "{b:?}");
    assert!(close(b[0].baseline, line(1) - b[0].top, 1e-4), "the container takes its first child's");

    // grid: one row aligned on baselines, a box beside an equation
    let g = layout(vec![
        node(None, "display: grid; grid-template-columns: auto auto; align-items: baseline", None),
        sized(0, "width: 1em; height: 4em", Some(3.0)),
        node(Some(0), "", Some(Leaf::Math(r"\frac{p}{q}"))),
    ]);
    assert!(close(g[1].top + 3.0, g[2].top + g[2].baseline, 1e-4), "{g:?}");

    // without a stated baseline a box has none, and aligns by its bottom edge (taffy's
    // synthesized baseline, version 4's behaviour)
    let n = layout(vec![
        node(None, "display: flex; align-items: baseline", None),
        sized(0, "width: 1em; height: 2em", None),
        node(Some(0), "", Some(text("Ruler"))),
    ]);
    assert!(n[1].baseline.is_nan());
    assert!(close(n[1].top + n[1].height, n[2].top + n[2].baseline, 1e-4), "{n:?}");
}

#[test]
fn scale_changes_no_identity() {
    let leaves = [Leaf::Math(SCALE_EQ), text("Seven lanterns")];
    for leaf in leaves {
        // one leaf per batch: its outlines, rules included, have the same indices
        let at = |s: Option<f32>| {
            let (b, _, o) = layout_and(vec![node(None, "display: flex", None), LayoutNode { scale: s, ..node(Some(0), "", Some(leaf)) }], vec![]);
            (b[1].content.clone().unwrap(), o)
        };
        let (base, o) = at(None);
        let id = |c: &Content| -> Vec<(u32, bool, u32, u32, (u32, u32))> {
            c.items.iter().map(|it| (it.outline, it.rule, it.rgba, it.node, it.source)).collect()
        };
        // scale 1 is no scale at all
        assert_eq!(bits(&at(Some(1.0)).0, &o), bits(&base, &o));
        for s in [0.5, 3.0, 7.25] {
            let (c, _) = at(Some(s));
            assert_eq!(id(&c), id(&base), "scale {s}");
            assert_eq!(c.syntax, base.syntax, "scale {s}");
        }
    }
    // a wrapped text leaf keeps its identity at the same effective wrap width: 9 em of
    // its own em in a 9-em box at scale 1 and in a 27-em box at scale 3
    let wrapped = |width: &str, s: f32| {
        let (b, _, _) = layout_and(
            vec![node(None, "display: flex; align-items: flex-start", None), scaled(0, width, text(SCALE_PARA), s)],
            vec![],
        );
        b[1].content.clone().unwrap()
    };
    let (one, three) = (wrapped("width: 9em", 1.0), wrapped("width: 27em", 3.0));
    assert!(one.depth > 1.0, "it wraps");
    let id = |c: &Content| -> Vec<(u32, u32, (u32, u32))> { c.items.iter().map(|it| (it.outline, it.node, it.source)).collect() };
    assert_eq!(id(&one), id(&three));
}

#[test]
fn a_scaled_leaf_at_zero_width_wraps_as_a_version_4_leaf() {
    // a content box of 0 em takes every break, as an unscaled leaf in the tree does
    let at = |s: Option<f32>| {
        let (b, _, o) = layout_and(
            vec![node(None, "display: flex; align-items: flex-start", None), LayoutNode { scale: s, ..node(Some(0), "width: 0em", Some(text("a b c"))) }],
            vec![],
        );
        (b[1].content.clone().unwrap(), o)
    };
    let (plain, o) = at(None);
    let (big, _) = at(Some(2.0));
    assert!(plain.depth > 1.5, "three lines: {plain:?}");
    assert_eq!(bits(&big, &o), bits(&times(&plain, 2.0), &o));
}

#[test]
fn scale_is_limited_to_a_range_whose_sums_stay_finite() {
    let first = |nodes: Vec<LayoutNode>| typeset_batch(&[Request::Layout(nodes)]).results.into_iter().next().unwrap();
    let row = || node(None, "display: flex; width: 1em", None);
    // past the range: refused, saying why
    for s in [1.8e38f32, 65536.0 * 2.0, 1.0 / 131072.0, f32::from_bits(1)] {
        let r = first(vec![row(), scaled(0, "min-width: 0em", text("m m"), s), scaled(0, "min-width: 0em", text("m m"), s)]);
        assert!(matches!(r, Err(ref e) if e.kind == ErrorKind::Invalid && e.message.contains("65536")), "scale {s}: {r:?}");
    }
    // at its ends: two leaves shrink into a 1-em row, and one fits a 0.5-em grid track,
    // with every box finite
    for s in [65536.0f32, 1.0 / 65536.0] {
        let b = layout(vec![row(), scaled(0, "min-width: 0em", text("m m"), s), scaled(0, "min-width: 0em", text("m m"), s)]);
        assert!(b.iter().all(|b| b.width.is_finite() && b.height.is_finite() && b.top.is_finite()), "scale {s}: {b:?}");
        assert!(b[1].width + b[2].width <= 1.0 + 1e-6, "scale {s}: {b:?}");
        let g = layout(vec![node(None, "display: grid; grid-template-columns: 0.5em", None), scaled(0, "min-width: 0em", text("m m"), s)]);
        assert!(g.iter().all(|b| b.width.is_finite() && b.height.is_finite()), "scale {s}: {g:?}");
        assert!(close(g[1].width, 0.5, 1e-6), "scale {s}: {g:?}");
    }
}

#[test]
fn a_scaled_leaf_at_the_ends_of_its_own_em() {
    // a positive width that rounds to 0 in the leaf's em wraps at every break, as 0 does
    let tiny_width = format!("width: 0.{}1em", "0".repeat(40));
    let (b, _, o) = layout_and(
        vec![
            node(None, "display: flex; align-items: flex-start", None),
            scaled(0, &tiny_width, text("a b c"), 65536.0),
            node(Some(0), "width: 0em", Some(text("a b c"))),
        ],
        vec![],
    );
    assert!(b[1].width > 0.0, "{:?}", b[1]);
    let narrow = b[2].content.as_ref().unwrap();
    assert!(narrow.depth > 1.5, "three lines");
    assert_eq!(bits(b[1].content.as_ref().unwrap(), &o), bits(&times(narrow, 65536.0), &o));
    // a width that overflows in the leaf's em sets it unwrapped
    let huge_width = format!("width: 1{}em", "0".repeat(34));
    let s = 1.0 / 65536.0;
    let (b, alone, o) = layout_and(
        vec![node(None, "display: flex; align-items: flex-start", None), scaled(0, &huge_width, text("a b c"), s)],
        vec![Request::Text(text_req("a b c"))],
    );
    assert!(b[1].width > 1e33, "{:?}", b[1]);
    assert_eq!(bits(b[1].content.as_ref().unwrap(), &o), bits(&times(&alone[0], s), &o));
}

/// Where a box's first baseline puts it in its parent's line: its reported baseline, or,
/// when it reports none, its bottom edge (as CSS synthesizes one).
fn baseline_line(b: &LayoutBox) -> f32 {
    b.top + if b.baseline.is_nan() { b.height } else { b.baseline }
}

#[test]
fn a_container_reports_the_baseline_its_layout_aligns_it_by() {
    // an inner row whose first child has no baseline and whose second states 3 em: CSS
    // takes the first item, synthesized from its bottom edge, so the row reports 1 em and
    // its outer row aligns it there, in flex and in grid
    for outer in ["display: flex; align-items: baseline", "display: grid; grid-template-columns: auto auto; align-items: baseline"] {
        let b = layout(vec![
            node(None, outer, None),
            node(Some(0), "display: flex", None),
            sized(1, "width: 1em; height: 1em", None),
            sized(1, "width: 1em; height: 4em", Some(3.0)),
            node(Some(0), "", Some(text("Ruler"))),
        ]);
        assert_eq!(b[1].baseline, 1.0, "{outer}: {:?}", b[1]);
        assert!(close(baseline_line(&b[1]), baseline_line(&b[4]), 1e-4), "{outer}: {b:?}");
        // two levels down, through padding: the stated box is the inner row's first item
        let d = layout(vec![
            node(None, outer, None),
            node(Some(0), "display: flex", None),
            node(Some(1), "display: flex; padding: 0.5em", None),
            sized(2, "width: 1em; height: 4em", Some(2.5)),
            node(Some(0), "", Some(text("Ruler"))),
        ]);
        assert!(close(d[1].baseline, 3.0, 1e-6), "{outer}: {:?}", d[1]);
        assert!(close(baseline_line(&d[1]), baseline_line(&d[4]), 1e-4), "{outer}: {d:?}");
    }
}

#[test]
fn an_absolutely_positioned_child_gives_its_container_no_baseline() {
    // the reviewer's probe: an absolute child stating 3 em at top: 1em comes first, and
    // the row's baseline is its in-flow text's
    let b = layout(vec![
        node(None, "display: flex; align-items: baseline", None),
        sized(0, "width: 0.5em; height: 1em", Some(0.5)),
        node(Some(0), "display: flex; position: relative", None),
        sized(2, "position: absolute; top: 1em; left: 0em; width: 1em; height: 4em", Some(3.0)),
        node(Some(2), "", Some(text("Ax"))),
    ]);
    assert!(close(b[2].baseline, b[4].top + b[4].baseline - b[2].top, 1e-6), "{b:?}");
    assert!(close(baseline_line(&b[2]), baseline_line(&b[1]), 1e-4), "{b:?}");
    // with only an absolute child, a row computes no baseline
    let n = layout(vec![node(None, "display: flex; position: relative", None), sized(0, "position: absolute; top: 1em; width: 1em; height: 1em", Some(3.0))]);
    assert!(n[0].baseline.is_nan(), "{n:?}");
}

#[test]
fn a_parent_aligns_a_height_dependent_container_by_a_preliminary_baseline() {
    // Y6's stated residue: a column justified to its end, stretched or sized by percentage
    // to a 10-em row, reports its final first baseline (9.75 em), while its flex or grid
    // parent aligned it by its baseline at its content height (0.75 em)
    for (outer, height) in [
        ("display: flex; align-items: baseline; height: 10em", "height: stretch"),
        ("display: grid; grid-template-columns: auto auto; grid-template-rows: 10em; align-items: baseline", "height: stretch"),
        ("display: grid; grid-template-columns: auto auto; grid-template-rows: 10em; align-items: baseline", "height: 100%"),
    ] {
        let column = format!("display: flex; flex-direction: column; justify-content: end; {height}");
        let b = layout(vec![
            node(None, outer, None),
            sized(0, "width: 0.5em; height: 1em", Some(0.75)),
            node(Some(0), &column, None),
            sized(2, "width: 1em; height: 1em", Some(0.75)),
        ]);
        assert!(close(b[2].height, 10.0, 1e-6) && close(b[2].baseline, 9.75, 1e-6), "{outer} / {height}: {b:?}");
        assert!(close(baseline_line(&b[1]), b[2].top + 0.75, 1e-6), "{outer} / {height}: {b:?}");
    }
}

#[test]
fn a_grid_takes_its_first_row_with_an_item_and_a_block_an_actual_baseline() {
    // the grid's first track is empty: its row 2 holds the one item, whose bottom edge is
    // synthesized since it has no baseline
    let g = layout(vec![node(None, "display: grid; grid-template-rows: 2em 2em", None), sized(0, "grid-row: 2; width: 1em; height: 1em", None)]);
    assert_eq!(g[0].baseline, 3.0, "{g:?}");
    // a block synthesizes nothing: with no child that has a baseline, it has none
    let b = layout(vec![node(None, "display: block", None), sized(0, "width: 1em; height: 1em", None)]);
    assert!(b[0].baseline.is_nan(), "{b:?}");
}

#[test]
fn grid_aligns_a_wrapping_row_by_its_min_content_baseline() {
    // Y6's stated residue: grid measures a baseline-aligned item's baseline at min-content
    // width. An inner row that wraps there (two 4-em items, each alone on a line) but not
    // at its 10-em column puts its first baseline elsewhere at the two widths, so the grid
    // aligns it by a baseline other than the one it reports.
    let b = layout(vec![
        node(None, "display: grid; grid-template-columns: 10em auto; align-items: baseline", None),
        node(Some(0), "display: flex; flex-wrap: wrap; align-items: baseline", None),
        sized(1, "width: 4em; height: 1em", None),
        sized(1, "width: 4em; height: 4em", Some(3.0)),
        sized(0, "width: 0.5em; height: 1em", Some(0.5)),
    ]);
    // at 10 em one line: the box with no baseline sits 2 em down, level with 3 em
    assert!(close(b[1].width, 10.0, 1e-6) && close(b[1].baseline, 3.0, 1e-6), "{b:?}");
    assert!(close(b[2].top, b[1].top + 2.0, 1e-6), "{b:?}");
    // the grid aligned it by its min-content baseline instead (1 em: the first line holds
    // the box with no baseline alone)
    assert!(close(baseline_line(&b[4]), b[1].top + 1.0, 1e-4), "{b:?}");
}

/// Trees for the baseline property: a parent aligned on baselines holding a reference box
/// and generated containers, nested, with wrapping rows, absolute children, stated and
/// unstated baselines and short text leaves. Every style is written for this test.
///
/// The property holds where a container's first baseline does not depend on the
/// dimensions a parent's preliminary layout differs in (Y6's residue): the generator
/// sets no height on a container (fixed, percentage or `stretch`) and justifies no
/// content toward the end, so its baseline does not depend on its height; under a grid
/// parent it also writes no wrapping row and no text, so the baseline does not depend on
/// its width either. Under a flex parent wrapping rows and text stay in, since flex lays an item
/// out at its final width.
struct BaselineTree {
    styles: Vec<String>,
    parent: Vec<Option<usize>>,
    leaf: Vec<Option<&'static str>>,
    baseline: Vec<Option<f32>>,
}

impl BaselineTree {
    fn push(&mut self, parent: Option<usize>, style: String, leaf: Option<&'static str>, baseline: Option<f32>) -> usize {
        self.styles.push(style);
        self.parent.push(parent);
        self.leaf.push(leaf);
        self.baseline.push(baseline);
        self.styles.len() - 1
    }

    fn nodes(&self) -> Vec<LayoutNode<'_>> {
        (0..self.styles.len())
            .map(|i| LayoutNode { baseline: self.baseline[i], ..node(self.parent[i], &self.styles[i], self.leaf[i].map(text)) })
            .collect()
    }
}

struct Lcg(u64);

impl Lcg {
    fn next(&mut self) -> u64 {
        self.0 = self.0.wrapping_mul(6364136223846793005).wrapping_add(1442695040888963407);
        self.0 >> 33
    }
    fn below(&mut self, n: u64) -> u64 {
        self.next() % n
    }
    fn em(&mut self, lo: u64, hi: u64) -> f32 {
        (lo + self.below(hi - lo + 1)) as f32 * 0.25
    }
}

/// A container under `parent`; `wraps`: whether its first baseline may depend on its width.
fn gen_container(t: &mut BaselineTree, r: &mut Lcg, parent: usize, depth: u32, wraps: bool) {
    let mut style = match r.below(if wraps { 6 } else { 5 }) {
        0 => "display: flex".to_string(),
        1 => "display: flex; flex-direction: column".to_string(),
        2 => "display: grid; grid-template-columns: 2em 2em".to_string(),
        3 => "display: block".to_string(),
        4 => "display: flex; flex-direction: row-reverse".to_string(),
        _ => format!("display: flex; flex-wrap: wrap; width: {}em", r.em(8, 20)),
    };
    for extra in ["align-items: baseline", "padding: 0.25em", "position: relative", "gap: 0.25em"] {
        if r.below(3) == 0 {
            style.push_str("; ");
            style.push_str(extra);
        }
    }
    let me = t.push(Some(parent), style, None, None);
    for _ in 0..(1 + r.below(4)) {
        match r.below(10) {
            0..=3 => {
                let stated = (r.below(5) < 3).then(|| r.em(0, 16) - 0.5);
                t.push(Some(me), format!("width: {}em; height: {}em", r.em(2, 12), r.em(2, 16)), None, stated);
            }
            4 => {
                let style = "position: absolute; top: 1em; left: 0em; width: 1em; height: 4em".to_string();
                t.push(Some(me), style, None, Some(3.0));
            }
            5 if wraps => {
                t.push(Some(me), String::new(), Some(["Ax", "Rule", "ab cd"][r.below(3) as usize]), None);
            }
            _ if depth < 3 => gen_container(t, r, me, depth + 1, wraps),
            _ => {
                t.push(Some(me), "width: 1em; height: 1em".to_string(), None, None);
            }
        }
    }
}

#[test]
fn every_container_reports_the_baseline_it_is_aligned_by() {
    let mut r = Lcg(20261207);
    for n in 0..200 {
        // under a flex row aligned on baselines: containers whose first baseline does not
        // depend on their height; under a grid row: nor on their width (see BaselineTree)
        let grid = n % 2 == 1;
        let mut t = BaselineTree { styles: vec![], parent: vec![], leaf: vec![], baseline: vec![] };
        let root = if grid { "display: grid; grid-template-columns: auto auto auto auto; align-items: baseline" } else { "display: flex; align-items: baseline" };
        t.push(None, root.to_string(), None, None);
        let reference = t.push(Some(0), "width: 0.5em; height: 1em".to_string(), None, Some(0.5));
        let start = t.styles.len();
        for _ in 0..(1 + r.below(3)) {
            gen_container(&mut t, &mut r, 0, 1, !grid);
        }
        let b = layout(t.nodes());
        let line = baseline_line(&b[reference]);
        for c in (start..t.styles.len()).filter(|&c| t.parent[c] == Some(0)) {
            assert!(close(baseline_line(&b[c]), line, 1e-4), "tree {n}, node {c}: {:?}\n{:?}\n{b:?}", t.styles, t.baseline);
        }
    }
}

#[test]
fn scale_and_stated_baseline_refusals() {
    let invalid = |nodes: Vec<LayoutNode>, what: &str| {
        let r = typeset_batch(&[Request::Layout(nodes)]).results.into_iter().next().unwrap();
        assert!(matches!(r, Err(ref e) if e.kind == ErrorKind::Invalid), "{what}: {r:?}");
    };
    let root = || node(None, "display: flex", None);
    for s in [0.0, -0.0, -1.0, f32::NAN, f32::INFINITY, f32::NEG_INFINITY] {
        invalid(vec![root(), scaled(0, "", text("x"), s)], &format!("scale {s}"));
    }
    invalid(vec![LayoutNode { scale: Some(2.0), ..root() }, node(Some(0), "", Some(text("x")))], "scale on a container");
    invalid(vec![root(), LayoutNode { scale: Some(2.0), ..sized(0, "width: 1em", None) }], "scale on a sized box");
    for v in [f32::NAN, f32::INFINITY, f32::NEG_INFINITY] {
        invalid(vec![root(), sized(0, "width: 1em", Some(v))], &format!("baseline {v}"));
    }
    invalid(vec![root(), LayoutNode { baseline: Some(1.0), ..node(Some(0), "", Some(text("x"))) }], "baseline on a leaf");
    invalid(vec![LayoutNode { baseline: Some(1.0), ..root() }, sized(0, "width: 1em", None)], "baseline on a container");
    // any finite baseline is a baseline
    for v in [-40.0, 0.0, 1e6] {
        let b = layout(vec![root(), sized(0, "width: 1em; height: 1em", Some(v))]);
        assert_eq!(b[1].baseline, v);
    }
}

/// (width, height, baseline) of node `i`.
fn whb(b: &[LayoutBox], i: usize) -> (f32, f32, f32) {
    (b[i].width, b[i].height, b[i].baseline)
}

#[test]
fn an_empty_grid_reserves_its_tracks() {
    // one fixed 4-em column, empty, in a row: it takes its 4 em
    let row = layout(vec![
        LayoutNode { parent: None, style: "display: flex", ..Default::default() },
        LayoutNode { parent: Some(0), style: "display: grid; grid-template-columns: 4em", ..Default::default() },
        LayoutNode { parent: Some(0), style: "", leaf: Some(Leaf::Math("x")), ..Default::default() },
    ]);
    assert_eq!(row[1].width, 4.0);
    assert_eq!(row[2].left, 4.0);
    // rows and the gap between them: 1 + 0.5 + 2 em
    let g = layout(vec![
        LayoutNode { parent: None, style: "display: flex; align-items: flex-start", ..Default::default() },
        LayoutNode { parent: Some(0), style: "display: grid; grid-template-rows: 1em 2em; row-gap: 0.5em; grid-template-columns: 3em 1em; column-gap: 0.25em", ..Default::default() },
    ]);
    assert_eq!((g[1].width, g[1].height), (4.25, 3.5));
    // its baseline is still the bottom-edge fallback: none of its own
    assert!(g[1].baseline.is_nan());
}

#[test]
fn an_empty_grid_in_the_layout_stages_shapes_keeps_its_gutters_and_tracks() {
    // the daemon's legacy column count: two auto columns with a 0.5-em gutter, empty,
    // nested in a row: the gutter is 0.5 em wide (the leaf measure gave 0)
    let b = layout(vec![
        LayoutNode { parent: None, style: "display: flex; gap: 0.1em; padding: 0em", ..Default::default() },
        LayoutNode { parent: Some(0), style: "display: grid; grid-template-columns: auto auto; column-gap: 0.5em; row-gap: 0em; flex-shrink: 0", ..Default::default() },
    ]);
    assert_eq!((b[1].width, b[1].height), (0.5, 0.0));
    // a row 2 wide, an empty 8-wide grid with one fixed 4-em column that may shrink: a
    // flex item's automatic minimum is its content's, here its track, so it keeps 4 em
    // and overflows the row by 2 (the leaf measure shrank it to 2)
    let b = layout(vec![
        LayoutNode { parent: None, style: "display: flex; width: 2em", ..Default::default() },
        LayoutNode { parent: Some(0), style: "display: grid; width: 8em; grid-template-columns: 4em; flex-shrink: 1", ..Default::default() },
    ]);
    assert_eq!(b[1].width, 4.0);
}

#[test]
fn an_empty_flex_or_block_container_is_laid_out_as_css_says() {
    // both dimensions stated: the aspect ratio is ignored (in a block parent, which hands
    // its width down, the leaf measure took the height from the ratio: 8 em)
    let b = layout(vec![
        LayoutNode { parent: None, style: "display: block", ..Default::default() },
        LayoutNode { parent: Some(0), style: "display: block; width: 12em; height: 6em; aspect-ratio: 1.5", ..Default::default() },
    ]);
    assert_eq!((b[1].width, b[1].height), (12.0, 6.0));
    // an empty column flex with a minimum height, margins and grow, inside a column flex:
    // its parent holds the 3 em and the two 0.5-em margins (the leaf measure left the
    // margins out of the parent's size)
    let b = layout(vec![
        LayoutNode { parent: None, style: "display: flex; flex-direction: column; align-items: flex-start", ..Default::default() },
        LayoutNode { parent: Some(0), style: "display: flex; flex-direction: column; min-height: 3em; margin: 0.5em; flex-grow: 1", ..Default::default() },
    ]);
    assert_eq!((b[1].top, b[1].height, b[0].height), (0.5, 3.0, 4.0));
}

#[test]
fn a_flex_container_handed_less_than_its_padding_keeps_its_padding() {
    // a row 1 em tall (its content box 0) stretches its items to 0: a column flex with
    // 0.1-em padding, empty or holding a box, keeps a border box of its padding, 0.2 em,
    // as the block and grid algorithms already floor it (the flex one gave 0)
    for kids in [false, true] {
        let mut nodes = vec![
            LayoutNode { parent: None, style: "display: flex; height: 1em; padding: 0.5em", ..Default::default() },
            LayoutNode { parent: Some(0), style: "display: flex; flex-direction: column; padding: 0.1em", ..Default::default() },
        ];
        if kids {
            nodes.push(LayoutNode { parent: Some(1), style: "width: 1em; height: 0em", ..Default::default() });
        }
        let b = layout(nodes);
        assert_eq!(b[1].height, 0.2, "with a child: {kids}");
    }
}

#[test]
fn an_empty_container_with_only_a_size_and_padding_is_laid_out_as_before() {
    for display in ["display: flex", "display: grid", "display: block", ""] {
        let b = layout(vec![
            LayoutNode { parent: None, style: "display: flex; align-items: baseline", ..Default::default() },
            LayoutNode { parent: Some(0), style: &format!("{display}; width: 3em; height: 1em; padding: 0.5em 0.25em"), ..Default::default() },
            LayoutNode { parent: Some(0), style: &format!("{display}; padding: 0.5em"), ..Default::default() },
            LayoutNode { parent: Some(0), style: "", leaf: Some(Leaf::Math("x")), ..Default::default() },
        ]);
        // border boxes (box-sizing is border-box): 3 x 1, and the padding's 1 x 1; no
        // baseline of their own
        assert_eq!((b[1].width, b[1].height), (3.0, 1.0), "{display}");
        assert_eq!((b[2].width, b[2].height), (1.0, 1.0), "{display}");
        assert!(b[1].baseline.is_nan() && b[2].baseline.is_nan(), "{display}");
    }
    // a sized box that states its baseline keeps it, and a leaf is a leaf
    let b = layout(vec![
        LayoutNode { parent: None, style: "display: flex", ..Default::default() },
        LayoutNode { parent: Some(0), style: "display: grid; grid-template-columns: 4em; width: 2em; height: 1em", baseline: Some(0.75), ..Default::default() },
        LayoutNode { parent: Some(0), style: "display: grid; grid-template-columns: 4em", leaf: Some(Leaf::Math("x")), ..Default::default() },
    ]);
    assert_eq!(whb(&b, 1), (2.0, 1.0, 0.75));
    assert!(b[2].width < 1.0, "a leaf is measured, whatever its display: {}", b[2].width);
}

#[test]
fn a_flex_line_whose_factors_sum_below_one_grows_and_shrinks_as_css_says() {
    let item = |s: &'static str| LayoutNode { parent: Some(0), style: s, ..Default::default() };
    let root = |s: &'static str| LayoutNode { parent: None, style: s, ..Default::default() };
    // a row 10 wide, two 2-wide items, gap 2, the first growing by 0.5: free space 4,
    // times 0.5 = 2 more for it (taffy subtracted the gap again and gave it none)
    let b = layout(vec![root("display: flex; width: 10em; gap: 2em"), item("width: 2em; height: 1em; flex-grow: 0.5"), item("width: 2em; height: 1em; flex-shrink: 0")]);
    assert_eq!((b[1].width, b[2].left), (4.0, 6.0));
    // shrinking: a row 10 wide, two 6-wide items, gap 2, the first shrinking by 0.5 and
    // the second not: free space -4, times 0.5 = -2 off the first
    let b = layout(vec![root("display: flex; width: 10em; gap: 2em"), item("width: 6em; height: 1em; flex-shrink: 0.5"), item("width: 6em; height: 1em; flex-shrink: 0")]);
    assert_eq!((b[1].width, b[2].left), (4.0, 6.0));
    // wrapped: the second line holds one 2-wide item growing by 0.25 and a fixed one; its
    // free space 10 - 2 - 2 - 2 = 4, times 0.25 = 1
    let b = layout(vec![
        root("display: flex; flex-wrap: wrap; width: 10em; column-gap: 2em"),
        item("width: 10em; height: 1em; flex-shrink: 0"),
        item("width: 2em; height: 1em; flex-grow: 0.25"),
        item("width: 2em; height: 1em; flex-shrink: 0"),
    ]);
    assert_eq!((b[2].width, b[3].left), (3.0, 5.0));
    // unchanged: factors summing to 1 or more take all the free space; with gap 0 the
    // two formulas agree
    let b = layout(vec![root("display: flex; width: 10em; gap: 2em"), item("width: 2em; height: 1em; flex-grow: 1"), item("width: 2em; height: 1em; flex-shrink: 0")]);
    assert_eq!(b[1].width, 6.0);
    let b = layout(vec![root("display: flex; width: 10em; gap: 2em"), item("width: 2em; height: 1em; flex-grow: 0.5"), item("width: 2em; height: 1em; flex-grow: 0.5")]);
    assert_eq!((b[1].width, b[2].width), (4.0, 4.0));
    let b = layout(vec![root("display: flex; width: 10em"), item("width: 2em; height: 1em; flex-grow: 0.5"), item("width: 2em; height: 1em; flex-shrink: 0")]);
    assert_eq!(b[1].width, 5.0);
}

/// S2's 18 layout boxes (flex and grid at 48 and 24 em) as f32 bits, every box field and
/// every item's outline, transform, colour, node and source, written to `$PLD_S2_DUMP`;
/// two builds are compared with `cmp` (run with `--ignored`).
#[test]
#[ignore]
fn s2_layout_dump() {
    let Ok(path) = std::env::var("PLD_S2_DUMP") else { return };
    let mut out = String::new();
    for b in [flex(48.0), flex(24.0), grid(48.0), grid(24.0)] {
        for x in &b {
            let f = [x.left, x.top, x.width, x.height, x.content_left, x.baseline].map(f32::to_bits);
            out += &format!("box {f:?}\n");
            if let Some(c) = &x.content {
                out += &format!("  content {:?}\n", [c.width, c.height, c.depth].map(f32::to_bits));
                for it in &c.items {
                    out += &format!("  item {} {} {:?} {} {} {:?}\n", it.outline, it.rule, it.transform.map(f32::to_bits), it.rgba, it.node, it.source);
                }
            }
        }
    }
    std::fs::write(path, out).unwrap();
}

#[test]
fn each_item_reports_its_exact_ink_box() {
    // the content's ink box is the union of the items' boxes, value for value; an item
    // that draws nothing (a space glyph) has NaN
    for tex in [r"\frac{a}{b} + \sqrt{x^2}", r"\text{a b} = \left( \frac{1}{2} \right)", r"\int_0^1 f"] {
        let c = math(tex);
        let drawn: Vec<[f32; 4]> = c.items.iter().map(|i| i.ink).filter(|b| !b[0].is_nan()).collect();
        assert!(!drawn.is_empty());
        let u = drawn.iter().fold([f32::INFINITY, f32::INFINITY, f32::NEG_INFINITY, f32::NEG_INFINITY], |u, b| {
            [u[0].min(b[0]), u[1].min(b[1]), u[2].max(b[2]), u[3].max(b[3])]
        });
        assert_eq!(u, c.ink, "{tex}");
        assert!(c.items.iter().all(|i| i.ink.iter().all(|v| v.is_nan()) || i.ink.iter().all(|v| v.is_finite())), "{tex}");
    }
    // a fraction bar's box is the bar
    let c = math(r"\frac{a}{b}");
    let bar = c.items.iter().find(|i| i.rule).unwrap();
    assert!(bar.ink[2] - bar.ink[0] > 0.4 && bar.ink[3] - bar.ink[1] < 0.06, "{:?}", bar.ink);
}

/// A leaf's box and the content set in it: (box width, box height, content width,
/// content height plus depth).
fn fit(b: &LayoutBox) -> (f32, f32, f32, f32) {
    let c = b.content.as_ref().expect("a leaf's content");
    (b.width, b.height, c.width, c.height + c.depth)
}

#[test]
fn a_text_leaf_wider_than_its_wrap_reports_the_setting_its_box_gets() {
    // a column 2 em wide, items at the start: the text's first word overflows 2 em, so
    // its box is that word's width, and it is set at that width; the square below starts
    // where the text's content ends (its size was the 2-em breaks' height with the
    // overflowing width)
    for scale in [None, Some(0.5)] {
        let b = layout(vec![
            LayoutNode { parent: None, style: "display: flex; flex-direction: column; align-items: flex-start; width: 2em", ..Default::default() },
            LayoutNode { parent: Some(0), style: "", leaf: Some(text("abcdefghijklmno a b c d e f g")), scale, ..Default::default() },
            LayoutNode { parent: Some(0), style: "width: 1em; height: 1em", ..Default::default() },
        ]);
        let (bw, bh, cw, chd) = fit(&b[1]);
        assert!(bw > 2.0, "{scale:?}: the first word overflows the column: {bw}");
        assert_eq!(bh, chd, "{scale:?}: the box is as tall as its content");
        assert!((bw - cw).abs() < 1e-4, "{scale:?}: the content is as wide as its box: {bw} {cw}");
        assert_eq!(b[2].top, b[1].top + b[1].height, "{scale:?}");
        // the overflowing word and the rest of the text: the rest fits beside or below it,
        // in fewer lines than the 2-em breaks gave
        let one_line = layout(vec![LayoutNode { parent: None, style: "", leaf: Some(text("abcdefghijklmno")), scale, ..Default::default() }]);
        assert!(bh < 4.0 * one_line[0].height, "{scale:?}: {bh} against a line of {}", one_line[0].height);
    }
    // the same in a grid whose items sit at the start of a 2-em column
    let b = layout(vec![
        LayoutNode { parent: None, style: "display: grid; grid-template-columns: 2em; justify-items: start", ..Default::default() },
        LayoutNode { parent: Some(0), style: "", leaf: Some(text("abcdefghijklmno a b c d e f g")), ..Default::default() },
        LayoutNode { parent: Some(0), style: "width: 1em; height: 1em", ..Default::default() },
    ]);
    let (bw, bh, cw, chd) = fit(&b[1]);
    assert!(bw > 2.0 && (bw - cw).abs() < 1e-4 && bh == chd, "grid: {:?}", fit(&b[1]));
    assert_eq!(b[2].top, b[1].top + b[1].height);
    // a ratio with no height to carry across does not give the width; an explicit
    // `stretch` does
    for (style, given) in [("aspect-ratio: 100", false), ("width: stretch", true)] {
        let b = layout(vec![
            LayoutNode { parent: None, style: "display: flex; flex-direction: column; align-items: flex-start; width: 2em", ..Default::default() },
            LayoutNode { parent: Some(0), style, leaf: Some(text("abcdefghijklmno a b c d e f g")), ..Default::default() },
            LayoutNode { parent: Some(0), style: "width: 1em; height: 1em", ..Default::default() },
        ]);
        let (bw, bh, _, chd) = fit(&b[1]);
        assert_eq!(bw == 2.0, given, "{style}: {bw}");
        assert_eq!(bh, chd, "{style}");
        assert_eq!(b[2].top, b[1].top + b[1].height, "{style}");
    }
    // a setting that passes its wrap by less than the slack keeps the wrap's width, so the
    // final setting is that one (a no-break space can shrink to fit the wrap)
    let b = layout(vec![
        LayoutNode { parent: None, style: "display: flex; flex-direction: column; align-items: flex-start; width: 4.61685em", ..Default::default() },
        LayoutNode { parent: Some(0), style: "", leaf: Some(text("word\u{00a0}word word word")), ..Default::default() },
    ]);
    let (_, bh, _, chd) = fit(&b[1]);
    assert_eq!(bh, chd, "{:?}", fit(&b[1]));
    // the box's width given: stretched to the column, or stated; the text is set at that
    // width and overflows it, as before
    for style in ["", "width: 2em"] {
        let root = if style.is_empty() { "display: flex; flex-direction: column; width: 2em" } else { "display: flex; flex-direction: column; align-items: flex-start; width: 2em" };
        let b = layout(vec![
            LayoutNode { parent: None, style: root, ..Default::default() },
            LayoutNode { parent: Some(0), style, leaf: Some(text("abcdefghijklmno a b c d e f g")), ..Default::default() },
            LayoutNode { parent: Some(0), style: "width: 1em; height: 1em", ..Default::default() },
        ]);
        let (bw, bh, cw, chd) = fit(&b[1]);
        assert_eq!(bw, 2.0, "{style:?}");
        assert!(cw > 2.0, "{style:?}: the word overflows its box: {cw}");
        assert_eq!(bh, chd, "{style:?}");
        assert_eq!(b[2].top, b[1].top + b[1].height, "{style:?}");
    }
}

/// A text request set alone, at a wrap width or unwrapped.
fn alone(t: &str, wrap: Option<f32>) -> Content {
    match typeset_batch(&[Request::Text(TextRequest { text: t, wrap, ..Default::default() })]).results.into_iter().next().unwrap() {
        Ok(Output::Content(c)) => c,
        other => panic!("{other:?}"),
    }
}

#[test]
fn a_text_set_at_its_own_width_keeps_its_lines() {
    // one line, set again at the width its unwrapped setting reports (an f32, which can
    // round below the line): still one line
    // the last string is over 4,900 em wide, past where 1e-4 em covers an f32 width's
    // rounding: the slack there is 2e-7 of the width
    let long = vec!["word"; 2003].join(" ");
    for t in ["word word word word word", "abcdefghijklmno a b c d e f g", "ab cd ef gh ij kl mn op", "a b c d", long.as_str()] {
        let free = alone(t, None);
        let again = alone(t, Some(free.width));
        assert_eq!((again.height, again.depth), (free.height, free.depth), "{t:?}");
    }
}

#[test]
fn a_wrapped_text_set_at_its_longest_line_keeps_its_lines() {
    // several lines, set again at their longest line's width: the same lines
    let t = "word word word word word word word word";
    let wrapped = alone(t, Some(13.0));
    assert!(wrapped.depth > 0.5, "it wraps: {wrapped:?}");
    let again = alone(t, Some(wrapped.width));
    assert_eq!((again.width, again.height, again.depth), (wrapped.width, wrapped.height, wrapped.depth));
}

#[test]
fn a_fit_content_text_leaf_holds_its_content_at_any_scale() {
    // one line and several lines, each in a column whose items sit at its start, set at
    // the leaf's own em and magnified: the box is as tall as the content the final pass
    // sets, and the item below starts where it ends
    let para = "the rate at which a sum of two odd but real terms can grow or end";
    for (t, column) in [("word word word word word", "display: flex; flex-direction: column; align-items: flex-start"), (para, "display: flex; flex-direction: column; align-items: flex-start; width: 6.5em")] {
        for scale in [None, Some(0.7f32), Some(1.3)] {
            let b = layout(vec![
                LayoutNode { parent: None, style: column, ..Default::default() },
                LayoutNode { parent: Some(0), style: "", leaf: Some(text(t)), scale, ..Default::default() },
                LayoutNode { parent: Some(0), style: "width: 1em; height: 1em", ..Default::default() },
            ]);
            let (_, bh, _, chd) = fit(&b[1]);
            assert!((bh - chd).abs() <= 1e-5 * chd.max(1.0), "{t:?} at {scale:?}: {:?}", fit(&b[1]));
            assert_eq!(b[2].top, b[1].top + b[1].height, "{t:?} at {scale:?}");
        }
    }
    // a grid with one `1fr` track and no width: the track takes the text's one-line width,
    // and the text stays on one line in it
    let b = layout(vec![
        LayoutNode { parent: None, style: "display: grid; grid-template-columns: 1fr", ..Default::default() },
        LayoutNode { parent: Some(0), style: "", leaf: Some(text("word word word word word")), ..Default::default() },
    ]);
    let one = alone("word word word word word", None);
    assert_eq!(fit(&b[1]), (one.width, one.height + one.depth, one.width, one.height + one.depth));
}

#[test]
fn a_single_line_column_settles_its_width_before_its_stretched_items() {
    // a column whose width comes from its content and is clamped by its max-width: CSS
    // settles that width (9 em) first, so the stretched text's height is found at 9 em, as
    // when the column states its width; the box below starts where the text ends
    let t = "word word word word word word word word";
    let column = |root: &'static str| {
        layout(vec![
            LayoutNode { parent: None, style: root, ..Default::default() },
            LayoutNode { parent: Some(0), style: "", leaf: Some(text(t)), ..Default::default() },
            LayoutNode { parent: Some(0), style: "width: 1em; height: 1em", ..Default::default() },
        ])
    };
    let bounded = column("display: flex; flex-direction: column; max-width: 9em");
    let (bw, bh, cw, chd) = fit(&bounded[1]);
    assert_eq!(bw, 9.0);
    assert!(cw <= 9.0, "the text is set at the column's width: {cw}");
    assert_eq!(bh, chd, "the box is as tall as its content");
    let one = alone(t, None);
    assert!(chd > one.height + one.depth + 0.5, "the text wraps at 9 em: {chd}");
    assert_eq!(bounded[2].top, bounded[1].top + bounded[1].height);
    assert_eq!(bounded[0].height, bounded[1].height + 1.0);
    // unchanged: a column that states its width; the bounded one is laid out as it is
    let stated = column("display: flex; flex-direction: column; width: 9em");
    assert_eq!(fit(&stated[1]), (9.0, chd, cw, chd));
    let boxes = |b: &[LayoutBox]| b.iter().map(|x| (x.left, x.top, x.width, x.height, x.content_left, x.content.clone())).collect::<Vec<_>>();
    assert_eq!(boxes(&bounded), boxes(&stated));

    // a column in a grid area that does not stretch it: its width is its fit-content in the
    // 2-em track, the text's overflowing first word; the text is found and set at that width
    let t = "abcdefghijklmno a b c d e f g";
    let b = layout(vec![
        LayoutNode { parent: None, style: "display: grid; justify-items: start; grid-template-columns: 2em", ..Default::default() },
        LayoutNode { parent: Some(0), style: "display: flex; flex-direction: column", ..Default::default() },
        LayoutNode { parent: Some(1), style: "", leaf: Some(text(t)), ..Default::default() },
        LayoutNode { parent: Some(1), style: "width: 1em; height: 1em", ..Default::default() },
    ]);
    let (bw, bh, cw, chd) = fit(&b[2]);
    let word = alone("abcdefghijklmno", None);
    assert_eq!(b[1].width, bw, "the text is as wide as its column");
    assert!((bw - word.width).abs() < 1e-4, "the column is the first word's width: {bw} {}", word.width);
    assert!((cw - bw).abs() < 1e-4, "{cw} {bw}");
    assert_eq!(bh, chd, "the box is as tall as its content");
    let set = alone(t, Some(bw));
    assert_eq!(chd, set.height + set.depth, "the text set at the column's width");
    assert!(chd < 2.0 * word.height + 1.0, "two lines, not the 2-em breaks: {chd}");
    assert_eq!(b[3].top, b[2].top + b[2].height);
    assert_eq!(b[1].height, b[2].height + 1.0);
}

#[test]
fn a_stretched_item_is_at_least_its_padding_wide() {
    // a column 10 em wide by its min-width; its stretched text's padding resolves to 6 em a
    // side against those 10 em, so the item's border box is its 12 em of padding (the
    // content box floors at 0, where each word is a line), not a 10-em box with a negative
    // content box
    let t = "a b c d";
    let b = layout(vec![
        LayoutNode { parent: None, style: "display: flex; flex-direction: column; min-width: 10em", ..Default::default() },
        LayoutNode { parent: Some(0), style: "padding: 0em 60%", leaf: Some(text(t)), ..Default::default() },
    ]);
    assert_eq!(b[0].width, 10.0);
    assert_eq!(b[1].width, 12.0);
    assert_eq!(b[1].content_left, b[1].left + 6.0);
    let (_, bh, _, chd) = fit(&b[1]);
    let words = alone(t, Some(0.0));
    assert_eq!(chd, words.height + words.depth, "the text set at a width of 0");
    assert_eq!(bh, chd);
    assert_eq!(b[0].height, bh);
}

#[test]
fn an_item_with_an_intrinsic_width_keyword_is_measured_at_it() {
    // a column bounded to 9 em holding a text whose width is max-content or min-content: the
    // text is as wide as the keyword says, and its height is its setting at that width, not
    // at the column's 9 em; the box below starts where it ends
    let t = "word word word word word word word word";
    for (width, wrap) in [("width: max-content", None), ("width: min-content", Some(0.0))] {
        let b = layout(vec![
            LayoutNode { parent: None, style: "display: flex; flex-direction: column; max-width: 9em", ..Default::default() },
            LayoutNode { parent: Some(0), style: width, leaf: Some(text(t)), ..Default::default() },
            LayoutNode { parent: Some(0), style: "width: 1em; height: 1em", ..Default::default() },
        ]);
        let (bw, bh, cw, chd) = fit(&b[1]);
        let set = alone(t, wrap);
        assert!((bw - set.width).abs() < 1e-4 && (cw - set.width).abs() < 1e-4, "{width}: {:?}", fit(&b[1]));
        assert_eq!((bh, chd), (set.height + set.depth, set.height + set.depth), "{width}");
        assert_eq!(b[2].top, b[1].top + b[1].height, "{width}");
    }
}

#[test]
fn a_wrapping_column_in_a_column_keeps_one_line_when_probed_for_its_width() {
    // a block with no width asks its column for a width under a min-content height probe;
    // the wrapping column inside has no height, so its two 3-em items stay on one line, 3 em
    // wide, in the probe as in the layout
    let b = layout(vec![
        LayoutNode { parent: None, style: "display: block", ..Default::default() },
        LayoutNode { parent: Some(0), style: "display: flex; flex-direction: column", ..Default::default() },
        LayoutNode { parent: Some(1), style: "display: flex; flex-direction: column; flex-wrap: wrap", ..Default::default() },
        LayoutNode { parent: Some(2), style: "width: 3em; height: 4em", ..Default::default() },
        LayoutNode { parent: Some(2), style: "width: 3em; height: 4em", ..Default::default() },
    ]);
    assert_eq!((b[0].width, b[1].width, b[2].width), (3.0, 3.0, 3.0));
    assert_eq!((b[4].left, b[4].top), (b[3].left, b[3].top + 4.0));
}

#[test]
fn a_column_measures_its_items_at_their_clamped_heights() {
    // a wrapping column 10 em tall by its height but 5 em by its max-height: its two 4-em
    // items wrap into two lines, 6 em wide, and the column holding it is 6 em wide too
    let b = layout(vec![
        LayoutNode { parent: None, style: "display: flex; flex-direction: column", ..Default::default() },
        LayoutNode {
            parent: Some(0),
            style: "display: flex; flex-direction: column; flex-wrap: wrap; height: 10em; max-height: 5em; flex-shrink: 0; align-self: flex-start",
            ..Default::default()
        },
        LayoutNode { parent: Some(1), style: "width: 3em; height: 4em", ..Default::default() },
        LayoutNode { parent: Some(1), style: "width: 3em; height: 4em", ..Default::default() },
    ]);
    assert_eq!((b[1].width, b[1].height), (6.0, 5.0));
    assert_eq!((b[3].left, b[3].top), (3.0, 0.0));
    assert_eq!(b[0].width, 6.0);
}

#[test]
fn a_keyword_width_is_clamped_before_the_item_is_measured() {
    // a text whose width is max-content but at most 4 em, in a 10-em column: its width is 4 em,
    // and its height is its setting at 4 em, not its one unbroken line
    let t = "word word word word word word word word";
    for column in ["display: flex; flex-direction: column; width: 10em", "display: flex; flex-direction: column"] {
        let b = layout(vec![
            LayoutNode { parent: None, style: column, ..Default::default() },
            LayoutNode { parent: Some(0), style: "width: max-content; max-width: 4em", leaf: Some(text(t)), ..Default::default() },
            LayoutNode { parent: Some(0), style: "width: 1em; height: 1em", ..Default::default() },
        ]);
        let (bw, bh, _, chd) = fit(&b[1]);
        let set = alone(t, Some(4.0));
        assert_eq!(bw, 4.0, "{column}");
        assert_eq!((bh, chd), (set.height + set.depth, set.height + set.depth), "{column}");
        assert_eq!(b[2].top, b[1].top + b[1].height, "{column}");
    }
}

#[test]
fn a_stretched_item_in_a_row_is_measured_with_the_padding_it_is_laid_out_with() {
    // a row 10 em wide and 2 em tall stretches a wrapping column whose vertical padding is 20%
    // of that width, 2 em a side: its content box is 0 tall, so its two 2-em items take a line
    // each, and its width, found from its content, is those two lines
    let b = layout(vec![
        LayoutNode { parent: None, style: "display: flex; width: 10em; height: 2em", ..Default::default() },
        LayoutNode { parent: Some(0), style: "display: flex; flex-direction: column; flex-wrap: wrap; padding: 20% 0em", ..Default::default() },
        LayoutNode { parent: Some(1), style: "width: 1em; height: 2em", ..Default::default() },
        LayoutNode { parent: Some(1), style: "width: 1em; height: 2em", ..Default::default() },
    ]);
    assert_eq!((b[1].width, b[1].height), (2.0, 4.0));
    assert_eq!((b[2].left, b[3].left), (0.0, 1.0));
}

#[test]
fn a_min_content_height_leaves_a_wrapping_column_on_one_line() {
    // a grid item whose width is max-content and height min-content: Chromium keeps the
    // unbounded wrapping column inside on one line, 3 em wide and 8 tall (taffy approximated a
    // multi-line container's min-content main size, §9.9.1, with a line per item, and gave 6)
    let b = layout(vec![
        LayoutNode { parent: None, style: "display: grid", ..Default::default() },
        LayoutNode { parent: Some(0), style: "display: flex; flex-direction: column; width: max-content; height: min-content", ..Default::default() },
        LayoutNode { parent: Some(1), style: "display: flex; flex-direction: column; flex-wrap: wrap", ..Default::default() },
        LayoutNode { parent: Some(2), style: "width: 3em; height: 4em", ..Default::default() },
        LayoutNode { parent: Some(2), style: "width: 3em; height: 4em", ..Default::default() },
    ]);
    let size = |x: &LayoutBox| (x.width, x.height);
    assert_eq!((size(&b[1]), size(&b[2])), ((3.0, 8.0), (3.0, 8.0)));
    assert_eq!((b[4].left, b[4].top), (b[3].left, b[3].top + 4.0));
    // the same where a package can state it: a grid's auto track, which measures its items
    // under a min-content height, holding a column that holds the wrapping column; and two
    // auto tracks in a 6-em grid, beside a 1-em box (Chromium: tracks 3 and 1, row 8)
    let wrapping = |grid: &'static str, extra: bool| {
        let mut n = vec![
            LayoutNode { parent: None, style: grid, ..Default::default() },
            LayoutNode { parent: Some(0), style: "display: flex; flex-direction: column", ..Default::default() },
            LayoutNode { parent: Some(1), style: "display: flex; flex-direction: column; flex-wrap: wrap", ..Default::default() },
            LayoutNode { parent: Some(2), style: "width: 3em; height: 4em", ..Default::default() },
            LayoutNode { parent: Some(2), style: "width: 3em; height: 4em", ..Default::default() },
        ];
        if extra {
            n.push(LayoutNode { parent: Some(0), style: "width: 1em; height: 1em", ..Default::default() });
        }
        layout(n)
    };
    let b = wrapping("display: grid", false);
    assert_eq!((b[0].width, size(&b[1]), size(&b[2])), (3.0, (3.0, 8.0), (3.0, 8.0)));
    let b = wrapping("display: grid; grid-template-columns: auto auto; height: 6em", true);
    assert_eq!((b[0].width, size(&b[1]), size(&b[2]), b[5].left), (4.0, (3.0, 8.0), (3.0, 8.0), 3.0));
    assert_eq!((b[4].left, b[4].top), (b[3].left, b[3].top + 4.0));
}

#[test]
fn a_grown_wrapping_column_is_at_least_its_one_line_tall() {
    // a wrapping column with basis 0 grown in a 6-em column, with no height of its own:
    // Chromium takes its automatic minimum height from its one line, 12 em, so it keeps that
    // line, 3 em wide, and overflows the column (taffy gave it 6 em and three lines in a 3-em
    // box); a box after it starts at 12 em
    let b = layout(vec![
        LayoutNode { parent: None, style: "display: flex; flex-direction: column; height: 6em", ..Default::default() },
        LayoutNode { parent: Some(0), style: "display: flex; flex-direction: column; flex-wrap: wrap; flex-basis: 0em; flex-grow: 1", ..Default::default() },
        LayoutNode { parent: Some(1), style: "width: 3em; height: 4em", ..Default::default() },
        LayoutNode { parent: Some(1), style: "width: 3em; height: 4em", ..Default::default() },
        LayoutNode { parent: Some(1), style: "width: 3em; height: 4em", ..Default::default() },
        LayoutNode { parent: Some(0), style: "width: 1em; height: 1em; flex-shrink: 0", ..Default::default() },
    ]);
    assert_eq!((b[0].width, b[1].width, b[1].height), (3.0, 3.0, 12.0));
    assert_eq!([b[2].left, b[3].left, b[4].left], [0.0, 0.0, 0.0]);
    assert_eq!([b[3].top, b[4].top, b[5].top], [4.0, 8.0, 12.0]);
}

#[test]
fn a_wrapping_column_measured_for_its_minimum_wraps_at_its_stated_height() {
    // a wrapping column 6 em tall in a 3 × 3 column shrinks to its automatic minimum height,
    // which a measurement of its content takes with its stated height as the limit its lines
    // wrap at: two lines of one 4-em item each, so 4 em; it keeps both lines, the second at
    // x = 3, and a box after it starts at 4 em (Chromium's answers)
    let b = layout(vec![
        LayoutNode { parent: None, style: "display: flex; flex-direction: column; width: 3em; height: 3em", ..Default::default() },
        LayoutNode { parent: Some(0), style: "display: flex; flex-direction: column; flex-wrap: wrap; height: 6em", ..Default::default() },
        LayoutNode { parent: Some(1), style: "width: 3em; height: 4em", ..Default::default() },
        LayoutNode { parent: Some(1), style: "width: 3em; height: 4em", ..Default::default() },
        LayoutNode { parent: Some(0), style: "width: 1em; height: 1em; flex-shrink: 0", ..Default::default() },
    ]);
    assert_eq!((b[1].width, b[1].height), (3.0, 4.0));
    assert_eq!((b[3].left, b[3].top), (3.0, 0.0));
    assert_eq!(b[4].top, 4.0);
}

#[test]
fn a_wrapping_columns_one_line_is_as_long_as_its_bounded_items() {
    // a wrapping column grown from basis 0 in a 3 × 6 column holds two items whose basis is 8 em
    // but whose max-height is 4 em: its one line is 8 em long, as its items' hypothetical
    // heights are, not 16 as their bases; the items stack and a box after it starts at 8 em
    // (Chromium's answers)
    let b = layout(vec![
        LayoutNode { parent: None, style: "display: flex; flex-direction: column; width: 3em; height: 6em", ..Default::default() },
        LayoutNode { parent: Some(0), style: "display: flex; flex-direction: column; flex-wrap: wrap; flex-basis: 0em; flex-grow: 1", ..Default::default() },
        LayoutNode { parent: Some(1), style: "width: 3em; height: 4em; flex-basis: 8em; max-height: 4em", ..Default::default() },
        LayoutNode { parent: Some(1), style: "width: 3em; height: 4em; flex-basis: 8em; max-height: 4em", ..Default::default() },
        LayoutNode { parent: Some(0), style: "width: 1em; height: 1em; flex-shrink: 0", ..Default::default() },
    ]);
    assert_eq!((b[1].width, b[1].height), (3.0, 8.0));
    assert_eq!((b[3].left, b[3].top), (0.0, 4.0));
    assert_eq!(b[4].top, 8.0);
}

// A flex row with no width that nothing stretches (an item of a column aligned other than
// stretch, a grid item justified other than stretch, an absolute box) is fit-content wide
// (css-sizing-3 §2.1): its max-content width if that fits the available width, else its
// min-content width floored by the available width. taffy gave it its items' flex bases
// (vendor/taffy/PATCHES.md). Each expectation is Chromium's.

#[test]
fn a_centered_row_shrinks_its_empty_item_to_its_content() {
    // the item's basis is 4 em but its max-content contribution is 0, so the row is 0 wide at
    // the middle of the 3-em column, not 4 wide
    let b = layout(vec![
        LayoutNode { parent: None, style: "display: flex; flex-direction: column; align-items: center; width: 3em", ..Default::default() },
        LayoutNode { parent: Some(0), style: "display: flex", ..Default::default() },
        LayoutNode { parent: Some(1), style: "flex-basis: 4em; height: 1em", ..Default::default() },
    ]);
    assert_eq!((b[1].left, b[1].width), (1.5, 0.0));
    assert_eq!(b[2].width, 0.0);
}

#[test]
fn a_centered_rows_width_follows_its_items_flex_fractions() {
    // a fixed 0.5-em item, a basis-0 grower 1.5 em wide and a basis-4 item 1 em wide: their
    // max-content contributions 0.5, 1.5 and 1 make the row's max-content width 3, not the
    // bases' 4.5 (css-flexbox-1 §9.9.1, each item by its own flex fraction, without §9.9.1.1's
    // shared line fraction, as Chromium measures it). Laid out 3 wide, the items then flex
    // to 0.5, 0 and 2.5.
    let b = layout(vec![
        LayoutNode { parent: None, style: "display: flex; flex-direction: column; align-items: center; width: 3em", ..Default::default() },
        LayoutNode { parent: Some(0), style: "display: flex", ..Default::default() },
        LayoutNode { parent: Some(1), style: "width: 0.5em; height: 0.5em; flex-shrink: 0", ..Default::default() },
        LayoutNode { parent: Some(1), style: "flex-basis: 0em; flex-grow: 1; width: 1.5em; height: 1em", ..Default::default() },
        LayoutNode { parent: Some(1), style: "flex-basis: 4em; width: 1em; height: 0.75em", ..Default::default() },
    ]);
    assert_eq!((b[1].left, b[1].width), (0.0, 3.0));
    assert_eq!((b[3].left, b[3].width), (0.5, 0.0));
    assert_eq!((b[4].left, b[4].width), (0.5, 2.5));
}

#[test]
fn an_end_justified_wrapping_row_is_as_wide_as_its_grown_item() {
    // a basis-0 grower 1.5 em wide: the row is 1.5 wide at the end of the 3-em track, not 0
    let b = layout(vec![
        LayoutNode { parent: None, style: "display: grid; width: 3em; grid-template-columns: auto", ..Default::default() },
        LayoutNode { parent: Some(0), style: "justify-self: end; display: flex; flex-wrap: wrap", ..Default::default() },
        LayoutNode { parent: Some(1), style: "flex-basis: 0em; flex-grow: 1; width: 1.5em; height: 1em", ..Default::default() },
    ]);
    assert_eq!((b[1].left, b[1].width), (1.5, 1.5));
    assert_eq!(b[2].width, 1.5);
}

#[test]
fn a_start_justified_row_and_an_absolute_row_are_fit_content_wide() {
    let b = layout(vec![
        LayoutNode { parent: None, style: "display: grid; width: 3em; grid-template-columns: auto", ..Default::default() },
        LayoutNode { parent: Some(0), style: "justify-self: start; display: flex", ..Default::default() },
        LayoutNode { parent: Some(1), style: "flex-basis: 4em; height: 1em", ..Default::default() },
    ]);
    assert_eq!((b[1].width, b[2].width), (0.0, 0.0));
    let b = layout(vec![
        LayoutNode { parent: None, style: "position: relative; width: 6em; height: 4em", ..Default::default() },
        LayoutNode { parent: Some(0), style: "display: flex; position: absolute; left: 0em; top: 0em", ..Default::default() },
        LayoutNode { parent: Some(1), style: "width: 0.5em; height: 0.5em; flex-shrink: 0", ..Default::default() },
        LayoutNode { parent: Some(1), style: "flex-basis: 0em; flex-grow: 1; width: 1.5em; height: 1em", ..Default::default() },
        LayoutNode { parent: Some(1), style: "flex-basis: 4em; width: 1em; height: 0.75em", ..Default::default() },
    ]);
    assert_eq!((b[1].width, b[1].height), (3.0, 1.0));
    assert_eq!((b[4].left, b[4].width), (0.5, 2.5));
}

#[test]
fn a_centered_row_wider_than_its_column_overflows_at_its_min_content_width() {
    // a wrapping row of 1-, 1.5- and 2-em items (min-content 2, max-content 4.5) beside a 2-em
    // item: the row's max-content width 6.5 does not fit the 3-em column, so it takes its
    // min-content width 2 + 2 = 4, centered and overflowing; its items then shrink by their
    // bases (4.5 and 2) to 36/13 and 16/13 em, and the wrapping item breaks its third item
    // onto a second line. taffy gave the row its bases' 6.5.
    let b = layout(vec![
        LayoutNode { parent: None, style: "display: flex; flex-direction: column; align-items: center; width: 3em", ..Default::default() },
        LayoutNode { parent: Some(0), style: "display: flex", ..Default::default() },
        LayoutNode { parent: Some(1), style: "display: flex; flex-wrap: wrap", ..Default::default() },
        LayoutNode { parent: Some(2), style: "width: 1em; height: 1em", ..Default::default() },
        LayoutNode { parent: Some(2), style: "width: 1.5em; height: 1em", ..Default::default() },
        LayoutNode { parent: Some(2), style: "width: 2em; height: 1em", ..Default::default() },
        LayoutNode { parent: Some(1), style: "width: 2em; height: 1em", ..Default::default() },
    ]);
    assert_eq!((b[1].left, b[1].width, b[1].height), (-0.5, 4.0, 2.0));
    assert!(close(b[2].width, 36.0 / 13.0, 1e-4) && close(b[6].width, 16.0 / 13.0, 1e-4), "{:?}", (b[2].width, b[6].width));
    assert_eq!((b[5].left, b[5].top), (-0.5, 1.0));
}

#[test]
fn a_fit_content_wrapping_row_breaks_its_lines_at_its_own_width() {
    // two empty items with basis 4: the centered wrapping row is 0 wide (its max-content
    // width), one item per line, where taffy gave it the column's 6 em (with the same two
    // lines)
    let b = layout(vec![
        LayoutNode { parent: None, style: "display: flex; flex-direction: column; align-items: center; width: 6em", ..Default::default() },
        LayoutNode { parent: Some(0), style: "display: flex; flex-wrap: wrap", ..Default::default() },
        LayoutNode { parent: Some(1), style: "flex-basis: 4em; height: 1em", ..Default::default() },
        LayoutNode { parent: Some(1), style: "flex-basis: 4em; height: 1em", ..Default::default() },
        LayoutNode { parent: Some(0), style: "width: 1em; height: 1em", ..Default::default() },
    ]);
    assert_eq!((b[1].left, b[1].width, b[1].height), (3.0, 0.0, 2.0));
    assert_eq!(b[3].top, 1.0);
    assert_eq!(b[4].top, 2.0);
}

#[test]
fn a_max_content_wrapping_row_breaks_its_lines_at_its_width() {
    // the root row's max-content width is 0 + 1 + 0 and two 0.5-em gaps, 2 em; its items'
    // bases (4, 1, 4) do not fit that, so each takes a line
    let b = layout(vec![
        LayoutNode { parent: None, style: "display: flex; flex-wrap: wrap; column-gap: 0.5em", ..Default::default() },
        LayoutNode { parent: Some(0), style: "flex-basis: 4em; height: 1em", ..Default::default() },
        LayoutNode { parent: Some(0), style: "width: 1em; height: 1em", ..Default::default() },
        LayoutNode { parent: Some(0), style: "flex-basis: 4em; height: 1em", ..Default::default() },
    ]);
    assert_eq!((b[0].width, b[0].height), (2.0, 3.0));
    assert_eq!((b[1].width, b[2].top, b[3].top), (2.0, 1.0, 2.0));
}

#[test]
fn a_fit_content_rows_item_that_cannot_grow_contributes_no_more_than_its_basis() {
    // a `width: 3em; flex-basis: 1em` item beside a 0.5-em one: an item that cannot grow
    // contributes at most its flex basis, so the centered row is 1.5 wide, not 3.5. Wrapping,
    // the row is at least its min-content width, the first item's unclamped 3 em.
    let row = |wrap: &'static str| {
        layout(vec![
            LayoutNode { parent: None, style: "display: flex; flex-direction: column; align-items: center; width: 6em", ..Default::default() },
            LayoutNode { parent: Some(0), style: wrap, ..Default::default() },
            LayoutNode { parent: Some(1), style: "width: 3em; flex-basis: 1em; height: 1em", ..Default::default() },
            LayoutNode { parent: Some(1), style: "width: 0.5em; height: 1em", ..Default::default() },
        ])
    };
    let b = row("display: flex");
    assert_eq!((b[1].left, b[1].width), (2.25, 1.5));
    assert_eq!((b[2].width, b[3].left), (1.0, 3.25));
    let b = row("display: flex; flex-wrap: wrap");
    assert_eq!((b[1].left, b[1].width), (1.5, 3.0));
    assert_eq!((b[2].width, b[3].left, b[3].top), (1.0, 2.5, 0.0));
}

#[test]
fn a_wrapping_row_sized_from_its_content_resolves_percentages_against_that_width() {
    // a `width: min-content` wrapping row holding a 75% item and a 2-em item is 2 wide; laid
    // out at 2 em the 75% item is 1.5 and the 2-em item takes a second line, so the row is 2
    // tall and the box after it starts at 2
    let b = layout(vec![
        LayoutNode { parent: None, style: "display: flex; flex-direction: column; align-items: flex-start; width: 6em", ..Default::default() },
        LayoutNode { parent: Some(0), style: "display: flex; flex-wrap: wrap; width: min-content", ..Default::default() },
        LayoutNode { parent: Some(1), style: "width: 75%; height: 1em", ..Default::default() },
        LayoutNode { parent: Some(1), style: "width: 2em; height: 1em", ..Default::default() },
        LayoutNode { parent: Some(0), style: "width: 1em; height: 1em", ..Default::default() },
    ]);
    assert_eq!((b[1].width, b[1].height), (2.0, 2.0));
    assert_eq!((b[2].width, b[3].top, b[4].top), (1.5, 1.0, 2.0));
}

#[test]
fn a_fit_content_wrapping_row_with_min_and_max_widths_wraps_at_its_inner_width() {
    // min-width 4 and max-width 8 with 1-em side padding: the row is 4 wide, 2 em inside,
    // so its two 1.5-em-basis items take a line each, not one line shrunk to 1 em each
    let b = layout(vec![
        LayoutNode { parent: None, style: "display: flex; flex-direction: column; align-items: center; width: 10em", ..Default::default() },
        LayoutNode { parent: Some(0), style: "display: flex; flex-wrap: wrap; min-width: 4em; max-width: 8em; padding: 0em 1em", ..Default::default() },
        LayoutNode { parent: Some(1), style: "flex-basis: 1.5em; height: 1em", ..Default::default() },
        LayoutNode { parent: Some(1), style: "flex-basis: 1.5em; height: 1em", ..Default::default() },
        LayoutNode { parent: Some(0), style: "width: 1em; height: 1em", ..Default::default() },
    ]);
    assert_eq!((b[1].left, b[1].width, b[1].height), (3.0, 4.0, 2.0));
    assert_eq!((b[2].width, b[3].left, b[3].top), (1.5, 4.0, 1.0));
    assert_eq!(b[4].top, 2.0);
}

#[test]
fn a_fit_content_wrapping_row_wraps_a_line_that_overflows_by_a_hair() {
    // items 64 and 64 + 1/1024 em in a 128-em column: the row is 128 wide and the second item
    // takes a second line, which the row's height counts
    let b = layout(vec![
        LayoutNode { parent: None, style: "display: flex; flex-direction: column; align-items: center; width: 128em", ..Default::default() },
        LayoutNode { parent: Some(0), style: "display: flex; flex-wrap: wrap", ..Default::default() },
        LayoutNode { parent: Some(1), style: "width: 64em; height: 1em", ..Default::default() },
        LayoutNode { parent: Some(1), style: "width: 64.0009765625em; height: 1em", ..Default::default() },
        LayoutNode { parent: Some(0), style: "width: 1em; height: 1em", ..Default::default() },
    ]);
    assert_eq!((b[1].width, b[1].height), (128.0, 2.0));
    assert_eq!((b[3].left, b[3].top), (0.0, 1.0));
    assert_eq!(b[4].top, 2.0);
}

#[test]
fn a_fit_content_wrapping_row_keeps_a_line_exactly_as_wide_as_itself() {
    // 0.1- and 0.2-em items behind 1 em of left padding: the row is as wide as its one line
    // plus the padding, and the line still fits it when it is laid out at that width
    let b = layout(vec![
        LayoutNode { parent: None, style: "display: flex; flex-direction: column; align-items: center; width: 6em", ..Default::default() },
        LayoutNode { parent: Some(0), style: "display: flex; flex-wrap: wrap; padding: 0em 0em 0em 1em", ..Default::default() },
        LayoutNode { parent: Some(1), style: "width: 0.1em; height: 1em", ..Default::default() },
        LayoutNode { parent: Some(1), style: "width: 0.2em; height: 1em", ..Default::default() },
        LayoutNode { parent: Some(0), style: "width: 1em; height: 1em", ..Default::default() },
    ]);
    assert!(close(b[1].width, 1.3, 1e-5), "{}", b[1].width);
    assert_eq!((b[1].height, b[3].top, b[4].top), (1.0, 0.0, 1.0));
}

#[test]
fn an_indefinite_flex_basis_does_not_cap_a_fit_content_rows_item() {
    // `width: 2em` with `flex-basis: content` (an empty item) or `flex-basis: 0%` (of the row's
    // indefinite width) beside a 0.5-em item: the basis is not definite, so it does not cap the
    // item's 2-em contribution and the row is 2.5 wide
    for basis in ["flex-basis: content", "flex-basis: 0%"] {
        let style = format!("width: 2em; {basis}; height: 1em");
        let b = layout(vec![
            LayoutNode { parent: None, style: "display: flex; flex-direction: column; align-items: center; width: 6em", ..Default::default() },
            LayoutNode { parent: Some(0), style: "display: flex", ..Default::default() },
            LayoutNode { parent: Some(1), style: &style, ..Default::default() },
            LayoutNode { parent: Some(1), style: "width: 0.5em; height: 1em", ..Default::default() },
        ]);
        assert_eq!((b[1].left, b[1].width), (1.75, 2.5), "{basis}");
    }
}

#[test]
fn a_fit_content_wrapping_rows_stretched_item_breaks_its_lines_at_the_rows_width() {
    // a `min-width: 4em` wrapping row with a `width: stretch` item and a 1-em item: the row is
    // 4 wide, the stretched item fills it, so the 1-em item takes a second line and the box
    // after the row starts at 2
    let b = layout(vec![
        LayoutNode { parent: None, style: "display: flex; flex-direction: column; align-items: center; width: 6em", ..Default::default() },
        LayoutNode { parent: Some(0), style: "display: flex; flex-wrap: wrap; min-width: 4em", ..Default::default() },
        LayoutNode { parent: Some(1), style: "width: stretch; height: 1em", ..Default::default() },
        LayoutNode { parent: Some(1), style: "width: 1em; height: 1em", ..Default::default() },
        LayoutNode { parent: Some(0), style: "width: 1em; height: 1em", ..Default::default() },
    ]);
    assert_eq!((b[1].left, b[1].width, b[1].height), (1.0, 4.0, 2.0));
    assert_eq!((b[2].width, b[3].left, b[3].top), (4.0, 1.0, 1.0));
    assert_eq!((b[4].left, b[4].top), (2.5, 2.0));
}

// A row's max-content width, and a single-line row's min-content width, clamp an item's
// contribution by its flex basis alone when that is a stated length, as current Chromium does:
// at most the basis for an item that cannot grow, at least it for one that cannot shrink, the
// basis clamped by the item's min and max widths (css-flexbox-1 §9.9.1). taffy clamped by the
// larger of the basis and the item's width, and did not clamp a measured contribution by the
// basis at all. A wrapping row's own min-content width (`width: min-content`) is still taffy's
// longest collected line of floored flex bases, not Chromium's largest min-content contribution
// (vendor/taffy/PATCHES.md). Each expectation is Chromium's.

#[test]
fn a_max_content_rows_item_that_cannot_grow_contributes_its_basis() {
    // `flex-basis: 1em; width: 1.5em`: the row is 1 wide, not 1.5
    let b = layout(vec![
        LayoutNode { parent: None, style: "display: flex; flex-direction: column; align-items: flex-start", ..Default::default() },
        LayoutNode { parent: Some(0), style: "display: flex; width: max-content", ..Default::default() },
        LayoutNode { parent: Some(1), style: "flex-basis: 1em; width: 1.5em; height: 1em", ..Default::default() },
    ]);
    assert_eq!((b[1].width, b[2].width), (1.0, 1.0));
}

#[test]
fn a_rows_flex_basis_from_its_content_clamps_its_items_by_their_bases() {
    // an unshrinkable row inside a row takes its max-content width as its basis: 0.5, then the
    // `flex-basis: 1em; width: 1.5em` item at its basis 1, then a 3-em item, with 0.5-em gaps:
    // 5.5, not 6
    let b = layout(vec![
        LayoutNode { parent: None, style: "display: flex; align-items: flex-start", ..Default::default() },
        LayoutNode { parent: Some(0), style: "display: flex; column-gap: 0.5em; flex-shrink: 0", ..Default::default() },
        LayoutNode { parent: Some(1), style: "width: 0.5em; height: 1em", ..Default::default() },
        LayoutNode { parent: Some(1), style: "flex-basis: 1em; width: 1.5em; height: 1em", ..Default::default() },
        LayoutNode { parent: Some(1), style: "width: 3em; height: 1em", ..Default::default() },
        LayoutNode { parent: Some(0), style: "width: 1em; height: 1em", ..Default::default() },
    ]);
    assert_eq!(b[1].width, 5.5);
    assert_eq!((b[3].width, b[4].left, b[5].left), (1.0, 2.5, 5.5));
}

#[test]
fn a_max_content_rows_item_that_cannot_shrink_contributes_at_least_its_basis() {
    // an empty item with `flex-basis: 1em; flex-grow: 1; flex-shrink: 0`: the row is 1 wide,
    // not 0
    let b = layout(vec![
        LayoutNode { parent: None, style: "display: flex; flex-direction: column; align-items: flex-start", ..Default::default() },
        LayoutNode { parent: Some(0), style: "display: flex; width: max-content", ..Default::default() },
        LayoutNode { parent: Some(1), style: "flex-basis: 1em; flex-grow: 1; flex-shrink: 0; height: 1em", ..Default::default() },
    ]);
    assert_eq!((b[1].width, b[2].width), (1.0, 1.0));
}

#[test]
fn a_max_content_wrapping_row_is_at_least_its_largest_items_unclamped_width() {
    // the `flex-basis: 1em; width: 1.5em` item contributes 1 to the line, but a wrapping row is
    // at least its min-content width, the item's unclamped 1.5: alone, the row is 1.5 wide with
    // the item at 1; beside a 3-em item the line's 1 + 3 wins
    let row = |second: bool| {
        let mut nodes = vec![
            LayoutNode { parent: None, style: "display: flex; flex-direction: column; align-items: flex-start", ..Default::default() },
            LayoutNode { parent: Some(0), style: "display: flex; flex-wrap: wrap; width: max-content", ..Default::default() },
            LayoutNode { parent: Some(1), style: "flex-basis: 1em; width: 1.5em; height: 1em", ..Default::default() },
        ];
        if second {
            nodes.push(LayoutNode { parent: Some(1), style: "width: 3em; height: 1em", ..Default::default() });
        }
        layout(nodes)
    };
    let b = row(false);
    assert_eq!((b[1].width, b[2].width), (1.5, 1.0));
    let b = row(true);
    assert_eq!((b[1].width, b[1].height, b[2].width, b[3].left), (4.0, 1.0, 1.0, 1.0));
}

#[test]
fn a_rows_max_content_keyword_width_agrees_with_its_fit_content_width() {
    // a `width: 3em; flex-basis: 1em` item beside a 0.5-em item in a centered 6-em column:
    // the row is 1.5 wide with `width: max-content` as with an automatic width
    for width in ["", "; width: max-content"] {
        let style = format!("display: flex{width}");
        let b = layout(vec![
            LayoutNode { parent: None, style: "display: flex; flex-direction: column; align-items: center; width: 6em", ..Default::default() },
            LayoutNode { parent: Some(0), style: &style, ..Default::default() },
            LayoutNode { parent: Some(1), style: "width: 3em; flex-basis: 1em; height: 1em", ..Default::default() },
            LayoutNode { parent: Some(1), style: "width: 0.5em; height: 1em", ..Default::default() },
        ]);
        assert_eq!((b[1].left, b[1].width), (2.25, 1.5), "{style}");
    }
}

#[test]
fn a_flex_basis_transferred_through_an_aspect_ratio_does_not_clamp_a_rows_item() {
    // `width: 2em; height: 1em; aspect-ratio: 1; flex-basis: content`: the flex base size, 1,
    // comes from the height through the ratio, so it is the content's and does not cap the
    // item's 2-em contribution: the row is 2 wide and the item keeps its base, 1
    let b = layout(vec![
        LayoutNode { parent: None, style: "display: flex; flex-direction: column; align-items: flex-start", ..Default::default() },
        LayoutNode { parent: Some(0), style: "display: flex; width: max-content", ..Default::default() },
        LayoutNode { parent: Some(1), style: "width: 2em; height: 1em; aspect-ratio: 1; flex-basis: content", ..Default::default() },
    ]);
    assert_eq!((b[1].width, b[2].width), (2.0, 1.0));
}

#[test]
fn a_rows_item_that_cannot_grow_contributes_its_hypothetical_size_with_its_aspect_ratios_minimum() {
    // `height: 1em; aspect-ratio: 2; flex-basis: 1em`: the automatic minimum width is the
    // height through the ratio, 2, so the item is 2 wide and contributes that, not its basis 1
    let b = layout(vec![
        LayoutNode { parent: None, style: "display: flex; flex-direction: column; align-items: flex-start", ..Default::default() },
        LayoutNode { parent: Some(0), style: "display: flex; width: max-content", ..Default::default() },
        LayoutNode { parent: Some(1), style: "height: 1em; aspect-ratio: 2; flex-basis: 1em", ..Default::default() },
    ]);
    assert_eq!((b[1].width, b[2].width), (2.0, 2.0));
    // with `width: 2em` beside a 0.5-em item in a centered 6-em column: 2.5 wide
    let b = layout(vec![
        LayoutNode { parent: None, style: "display: flex; flex-direction: column; align-items: center; width: 6em", ..Default::default() },
        LayoutNode { parent: Some(0), style: "display: flex", ..Default::default() },
        LayoutNode { parent: Some(1), style: "width: 2em; height: 1em; aspect-ratio: 2; flex-basis: 1em", ..Default::default() },
        LayoutNode { parent: Some(1), style: "width: 0.5em; height: 1em", ..Default::default() },
    ]);
    assert_eq!((b[1].left, b[1].width, b[2].width, b[3].left), (1.75, 2.5, 2.0, 3.75));
}

#[test]
fn a_wrapping_rows_max_content_width_puts_its_items_on_one_line_before_its_max_width() {
    // a `width: max-content; max-width: 4em` wrapping row holding a 3-em-basis wrapping row of
    // two 2-em items and a 3-em item: its max-content width is 3 + 3 on one line, limited to 4,
    // not its widest line collected against the max width, 3; the items then take two lines
    let b = layout(vec![
        LayoutNode { parent: None, style: "display: flex; flex-direction: column; align-items: flex-start", ..Default::default() },
        LayoutNode { parent: Some(0), style: "display: flex; flex-wrap: wrap; width: max-content; max-width: 4em", ..Default::default() },
        LayoutNode { parent: Some(1), style: "display: flex; flex-wrap: wrap; flex-basis: 3em", ..Default::default() },
        LayoutNode { parent: Some(2), style: "width: 2em; height: 1em; flex-shrink: 0", ..Default::default() },
        LayoutNode { parent: Some(2), style: "width: 2em; height: 1em; flex-shrink: 0", ..Default::default() },
        LayoutNode { parent: Some(1), style: "width: 3em; height: 1em; flex-shrink: 0", ..Default::default() },
    ]);
    assert_eq!((b[1].width, b[1].height, b[2].width, b[5].top), (4.0, 3.0, 3.0, 2.0));
}

#[test]
fn a_wrapping_rows_max_content_width_is_floored_by_its_largest_items_unclamped_width_alone() {
    // a 1-em-wide item with `flex-basis: 5em; flex-grow: 1; flex-shrink: 0` contributes its base
    // 5, and a 2-em item with a -6-em left margin -4: the line sums to 1, and the floor is the
    // largest unclamped contribution, 1, not the clamped 5
    let b = layout(vec![
        LayoutNode { parent: None, style: "display: flex; flex-direction: column; align-items: flex-start", ..Default::default() },
        LayoutNode { parent: Some(0), style: "display: flex; flex-wrap: wrap; width: max-content", ..Default::default() },
        LayoutNode { parent: Some(1), style: "width: 1em; flex-basis: 5em; flex-grow: 1; flex-shrink: 0; height: 1em", ..Default::default() },
        LayoutNode { parent: Some(1), style: "width: 2em; height: 1em; margin: 0em 0em 0em -6em", ..Default::default() },
    ]);
    assert_eq!((b[1].width, b[2].width, b[3].left), (1.0, 5.0, -1.0));
}

#[test]
fn a_rows_stretched_aspect_ratio_item_contributes_its_ratios_width() {
    // in a 1-em-high `width: max-content` row, a growable `aspect-ratio: 2` item stretched to
    // 1 em holding six 0.5-em boxes that wrap contributes the ratio's 2, its width floored by
    // its min-content width, not its content's max-content 3
    let mut nodes = vec![
        LayoutNode { parent: None, style: "display: flex; flex-direction: column; align-items: flex-start", ..Default::default() },
        LayoutNode { parent: Some(0), style: "display: flex; width: max-content; height: 1em", ..Default::default() },
        LayoutNode { parent: Some(1), style: "aspect-ratio: 2; flex-grow: 1", ..Default::default() },
        LayoutNode { parent: Some(2), style: "display: flex; flex-wrap: wrap", ..Default::default() },
    ];
    for _ in 0..6 {
        nodes.push(LayoutNode { parent: Some(3), style: "width: 0.5em; height: 0.5em; flex-shrink: 0", ..Default::default() });
    }
    let b = layout(nodes);
    assert_eq!((b[1].width, b[2].width, b[8].top), (2.0, 2.0, 0.5));
}
