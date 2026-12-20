//! A math group `{…}` that is not a command's argument is an ordinary atom (The TeXbook,
//! ch. 17): TeX sets its list as one box, spaced from its neighbours as an ordinary atom,
//! unless the list is a lone ordinary atom without scripts, which it unpacks (§1186). So
//! `1{,}000` has no thin space after its comma, `4{:}58` and `a{=}b` no relation spaces,
//! `1{+}2` no binary ones. The library emitted the group's atoms into the surrounding list,
//! where Typst spaced each by its own class.
//!
//! Expected values are LaTeX's (TeX Live 2026; article with amsmath and amssymb, the fonts
//! Manim's template loads; each case `$\displaystyle …$` in an hbox): each glyph's origin
//! in em, y up, relative to the first glyph, read from the DVI with `dvitype`.
use palladion_typeset::{Output, Request, debug_typst, typeset_batch};

/// Every glyph the library draws, in its order: (source, x, y) relative to the first.
fn glyphs(tex: &str) -> Vec<(String, f64, f64)> {
    let b = typeset_batch(&[Request::Math(tex)]);
    let Ok(Output::Content(c)) = &b.results[0] else { panic!("{tex}: {:?}", b.results[0]) };
    let items: Vec<_> = c.items.iter().filter(|it| !it.rule).collect();
    let (x0, y0) = (f64::from(items[0].transform[4]), f64::from(items[0].transform[5]));
    items
        .iter()
        .map(|it| {
            let (s, e) = it.source;
            let src = tex.get(s as usize..e as usize).unwrap_or("").to_string();
            (src, f64::from(it.transform[4]) - x0, f64::from(it.transform[5]) - y0)
        })
        .collect()
}

/// Each case's glyphs against LaTeX's: the same sources in the same order, each at its
/// origin within `tol` em.
fn assert_at(cases: &[(&str, &[(&str, f64, f64)])], tol: f64) {
    let mut bad = Vec::new();
    for &(tex, want) in cases {
        let got = glyphs(tex);
        let ok = got.len() == want.len()
            && got.iter().zip(want).all(|((s, x, y), (ws, wx, wy))| s == ws && (x - wx).abs() <= tol && (y - wy).abs() <= tol);
        if !ok {
            bad.push(format!("{tex}: got {got:?}, latex {want:?}"));
        }
    }
    assert!(bad.is_empty(), "{}", bad.join("\n"));
}

const TOL: f64 = 0.003;

#[test]
fn a_braced_symbol_is_an_ordinary_atom() {
    assert_at(
        &[
            // the decimal comma: no thin space after it (owner strings: 1{,}000{,}000)
            (r"1{,}5", &[("1", 0.0, 0.0), (",", 0.5, 0.0), ("5", 0.7778, 0.0)]),
            // a clock's colon (issue #489): no relation spaces
            (r"4{:}58", &[("4", 0.0, 0.0), (":", 0.5, 0.0), ("5", 0.7778, 0.0), ("8", 1.2778, 0.0)]),
            // no binary spaces
            (r"1{+}2", &[("1", 0.0, 0.0), ("+", 0.5, 0.0), ("2", 1.2778, 0.0)]),
            (r"7k{+}14", &[("7", 0.0, 0.0), ("k", 0.5, 0.0), ("+", 1.0521, 0.0), ("1", 1.8299, 0.0), ("4", 2.3299, 0.0)]),
            (r"a{-}b", &[("a", 0.0, 0.0), ("-", 0.5286, 0.0), ("b", 1.3064, 0.0)]),
            (r"x{+}{-}y", &[("x", 0.0, 0.0), ("+", 0.5715, 0.0), ("-", 1.3493, 0.0), ("y", 2.1271, 0.0)]),
            // no relation spaces
            (r"a{=}b", &[("a", 0.0, 0.0), ("=", 0.5286, 0.0), ("b", 1.3064, 0.0)]),
        ],
        TOL,
    );
}

#[test]
fn a_group_of_several_atoms_is_one_ordinary_box() {
    assert_at(
        &[
            // its atoms spaced among themselves, the box ordinary to its neighbours
            (r"a{b=c}d", &[("a", 0.0, 0.0), ("b", 0.5286, 0.0), ("=", 1.2355, 0.0), ("c", 2.2911, 0.0), ("d", 2.7238, 0.0)]),
            // a binary atom first in the group is ordinary there (rule 5)
            (r"a+{b+c}", &[("a", 0.0, 0.0), ("+", 0.7508, 0.0), ("b", 1.7508, 0.0), ("+", 2.4022, 0.0), ("c", 3.4022, 0.0)]),
            // an Inner atom in braces is ordinary: no thin spaces beside it
            (r"a{\left(x\right)}b", &[("a", 0.0, 0.0), ("(", 0.5286, 0.0), ("x", 0.9175, 0.0), (")", 1.489, 0.0), ("b", 1.8779, 0.0)]),
            // a script inside a group that is not a nucleus
            (r"a{p'}b", &[("a", 0.0, 0.0), ("p", 0.5286, 0.0), ("'", 1.0317, 0.4129), ("b", 1.3123, 0.0)]),
            // inside a greedy command's argument
            (r"\displaystyle a{=}b", &[("a", 0.0, 0.0), ("=", 0.5286, 0.0), ("b", 1.3064, 0.0)]),
        ],
        TOL,
    );
    // a braced nucleus (values_and_nuclei.rs) keeps a lone symbol's source as well
    assert_at(&[(r"a{,}^2b", &[("a", 0.0, 0.0), (",", 0.5286, 0.0), ("2", 0.8064, 0.4129), ("b", 1.255, 0.0)])], 0.004);
    // in a script
    assert_at(&[(r"x_{a{=}b}", &[("x", 0.0, 0.0), ("a", 0.5715, -0.15), ("=", 1.0053, -0.15), ("b", 1.6192, -0.15)])], 0.004);
}

#[test]
fn nested_groups_are_one_ordinary_box() {
    assert_at(
        &[
            (r"a{{=}}b", &[("a", 0.0, 0.0), ("=", 0.5286, 0.0), ("b", 1.3064, 0.0)]),
            (r"1{{,}}5", &[("1", 0.0, 0.0), (",", 0.5, 0.0), ("5", 0.7778, 0.0)]),
            (r"a{b{=}c}d", &[("a", 0.0, 0.0), ("b", 0.5286, 0.0), ("=", 0.9578, 0.0), ("c", 1.7355, 0.0), ("d", 2.1683, 0.0)]),
        ],
        TOL,
    );
}

#[test]
fn arguments_and_ungrouped_atoms_keep_their_spacing() {
    assert_at(
        &[
            (r"a+b", &[("a", 0.0, 0.0), ("+", 0.7508, 0.0), ("b", 1.7508, 0.0)]),
            (r"a,b", &[("a", 0.0, 0.0), (",", 0.5286, 0.0), ("b", 0.973, 0.0)]),
            (r"x^{2}+1", &[("x", 0.0, 0.0), ("2", 0.5715, 0.4129), ("+", 1.2424, 0.0), ("1", 2.2424, 0.0)]),
            (r"5\,\mathrm{kg}=m", &[("5", 0.0, 0.0), ("k", 0.6667, 0.0), ("g", 1.1944, 0.0), ("=", 1.9861, 0.0), ("m", 3.0417, 0.0)]),
        ],
        TOL,
    );
    // a fraction's and a radical's arguments are theirs, not groups of the outer list
    let at = |tex: &str, src: &str, n: usize| glyphs(tex).into_iter().filter(|(s, ..)| s == src).nth(n).map(|(_, x, y)| (x, y)).unwrap();
    let (x, _) = at(r"a+\frac{a}{b}", "+", 0);
    assert!((x - 0.7508).abs() <= TOL, "{x}");
    let (x, _) = at(r"a+\sqrt{x}", "x", 0);
    assert!((x - 2.5841).abs() <= TOL, "{x}");
    // the emitted Typst boxes no argument: a command's braces, a script's, a lone atom's
    for tex in [r"\frac{a+b}{c=d}", r"\sqrt{a+b}", r"x^{a,b}", r"x_{=}", r"{x}+{2}", r"\mathrm{kg}"] {
        let t = debug_typst(tex).unwrap();
        let want = usize::from(tex.starts_with(r"\mathrm"));
        assert_eq!(t.matches("class(\"normal\"").count(), want, "{tex}: {t}");
    }
}

#[test]
fn a_group_is_a_box_whatever_it_holds() {
    // a text run first in a group trims the space before itself; the box holds it
    // (public strings: `{\text{m} / \text{s}}`)
    for (tex, n) in [(r"a{\text{hi}+b}c", 6), (r"c={\text{m}/\text{s}}", 5), (r"x{\text{m}}^2", 3), (r"{\text{m}/\text{s}}^2", 4)] {
        let g = glyphs(tex);
        assert_eq!(g.len(), n, "{tex}: {g:?}");
    }
    let x = |tex: &str, src: &str| glyphs(tex).into_iter().find(|(s, ..)| s == src).map(|(_, x, _)| x).unwrap();
    // a greedy command's argument is a list: a group alone in it is still a group
    assert!((x(r"a\displaystyle{=}", "=") - 0.5286).abs() <= TOL);
    // a decorated relation in braces is an ordinary box
    assert!((x(r"a{\overset{A}{=}}b", "=") - 0.5286).abs() <= TOL);
    assert!((x(r"a{\overset{A}{=}}b", "b") - 1.3064).abs() <= TOL);
    // (not yet a lone large operator: Typst's class would cost its display size, so it
    // stays an operator, spaced as one; latex puts b at 1.973 in `a{\sum\limits}b`)
    // (nor as a script's nucleus, where a declaration or `\limits` holds it)
    for tex in [r"a{\sum}b", r"a{\sum\limits}b", r"a{{\int}}b", r"a{\relax\sum}b", r"a{\displaystyle\sum}b", r"{\sum\limits}_{i=1}", r"{\displaystyle\sum}_{i=1}"] {
        assert!(!debug_typst(tex).unwrap().contains("class("), "{tex}");
    }
    // a declaration and the list it holds are the group's list, not a lone atom
    assert_at(
        &[
            (r"a{\displaystyle =b}c", &[("a", 0.0, 0.0), ("=", 0.5286, 0.0), ("b", 1.5841, 0.0), ("c", 2.0133, 0.0)]),
        ],
        TOL,
    );
    // a postfix command keeps the class of the operator before it: no thin spaces
    assert!((x(r"a{\lim\limits}b", "b") - 1.9175).abs() <= TOL);
}
