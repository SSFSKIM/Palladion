//! What a math result reports about its source (contract Y6, K3.f): where a script
//! attaches, the range of each item a text run sets, and the items no source token makes.
//! Every string here was written for the mechanism it checks.
use palladion_typeset::{Content, NONE, Output, Request, typeset_batch};

fn math(tex: &str) -> Content {
    let b = typeset_batch(&[Request::Math(tex)]);
    match b.results.into_iter().next().unwrap() {
        Ok(Output::Content(c)) => c,
        other => panic!("{tex}: {other:?}"),
    }
}

/// Byte range of the `n`th occurrence of `pat` in `tex`.
fn nth(tex: &str, pat: &str, n: usize) -> (u32, u32) {
    let s = tex.match_indices(pat).nth(n).unwrap_or_else(|| panic!("{pat:?} #{n} in {tex:?}")).0;
    (s as u32, (s + pat.len()) as u32)
}

fn children(c: &Content, id: u32) -> Vec<u32> {
    (0..c.syntax.len() as u32).filter(|&k| c.syntax[k as usize].parent == id).collect()
}

/// A subtree as text: each node's kind and the source it covers, children nested; the
/// text wrappers (`ItemText`, `TokenWord`) are flattened when `flat`.
fn shape(tex: &str, c: &Content, id: u32, flat: bool) -> String {
    let n = &c.syntax[id as usize];
    let kids: Vec<String> = children(c, id).into_iter().map(|k| shape(tex, c, k, flat)).collect();
    if flat && matches!(n.kind, "ItemText" | "TokenWord") {
        return kids.join(" ");
    }
    let text = if n.start == NONE { "?" } else { &tex[n.start as usize..n.end as usize] };
    if kids.is_empty() { format!("{}{text:?}", n.kind) } else { format!("{}{text:?}[{}]", n.kind, kids.join(" ")) }
}

/// The outermost attach node whose range starts at `at` (the nucleus's first byte).
fn attach_at(c: &Content, at: u32) -> u32 {
    (0..c.syntax.len() as u32)
        .find(|&k| c.syntax[k as usize].kind == "ItemAttachComponent" && c.syntax[k as usize].start == at)
        .unwrap_or_else(|| panic!("no attach node starts at {at}: {:?}", c.syntax))
}

/// The nucleus-with-scripts subtree of `nucleus` in `tex`, beside the same in `alone`.
fn same_subtree(alone: &str, tex: &str, nucleus_at: usize) {
    let (a, t) = (math(alone), math(tex));
    let lhs = shape(alone, &a, attach_at(&a, 0), true);
    let rhs = shape(tex, &t, attach_at(&t, nucleus_at as u32), true);
    assert_eq!(lhs, rhs, "{alone:?} against {tex:?}");
}

#[test]
fn a_script_attaches_to_the_item_immediately_before_it() {
    // (the nucleus alone, the nucleus after a run, where the nucleus starts)
    for (alone, tex) in [
        ("x^2", "ax^2"),
        ("x^2", "a x^2"),
        ("x_i^2", "a+x_i^2"),
        ("x_i^2", "a + x_i^2 + b"),
        ("x^{2}_{i}", "a+x^{2}_{i}"),
        ("c^2_i", "a+bc^2_i"),
        ("f'_0", "a+f'_0"),
        ("x_0'", "a+x_0'"),
        ("x'_0", "a+x'_0"),
        ("f''_0", "a+f''_0"),
        ("b'", "ab'"),
        ("x_i^2", r"a\,x_i^2"),
    ] {
        let at = tex.rfind(alone.chars().next().unwrap()).unwrap();
        same_subtree(alone, tex, at);
    }
}

#[test]
fn the_run_before_a_nucleus_is_its_siblings() {
    let tex = "a+x_i^2";
    let c = math(tex);
    let root: Vec<String> = children(&c, 0).into_iter().map(|k| shape(tex, &c, k, true)).collect();
    assert_eq!(root[..2], [r#"Char"a""#.to_string(), r#"Char"+""#.to_string()]);
    assert_eq!(root.len(), 3, "{root:?}");
    // two scripts nest in source order: the outer base holds only the inner attach
    let outer = attach_at(&c, 2);
    let base = children(&c, outer)[0];
    assert_eq!(c.syntax[base as usize].kind, "ClauseArgument");
    let inner = children(&c, base);
    assert_eq!(inner.len(), 1);
    assert_eq!(shape(tex, &c, inner[0], true), r#"ItemAttachComponent"x_i"[ClauseArgument"x"[Char"x"] TokenUnderscore"_" Char"i"]"#);
    // three levels on one nucleus: f, f', f'', f''_0
    let tex = "a+f''_0";
    let c = math(tex);
    let mut depth = 0;
    let mut at = attach_at(&c, 2);
    loop {
        depth += 1;
        let base = children(&c, at)[0];
        match children(&c, base).as_slice() {
            [k] if c.syntax[*k as usize].kind == "ItemAttachComponent" => at = *k,
            _ => break,
        }
    }
    assert_eq!(depth, 3, "{:?}", c.syntax);
}

#[test]
fn whitespace_before_a_script_stays_in_the_ranges() {
    let tex = "ab ^2 _i";
    let c = math(tex);
    let outer = attach_at(&c, 1);
    let base = children(&c, outer)[0];
    let inner = children(&c, base)[0];
    let n = &c.syntax[inner as usize];
    assert_eq!(&tex[n.start as usize..n.end as usize], "b ^2");
    let clause = &c.syntax[children(&c, inner)[0] as usize];
    assert_eq!(&tex[clause.start as usize..clause.end as usize], "b ");
}

#[test]
fn groups_and_environments_take_their_scripts_as_before() {
    for (tex, nucleus) in [(r"b\left( a \right)^2_i", 1), (r"a\begin{pmatrix} 1 \end{pmatrix}^T_i", 1)] {
        let c = math(tex);
        let outer = attach_at(&c, nucleus);
        let base = children(&c, outer)[0];
        assert_eq!(children(&c, base).len(), 1, "{tex}");
    }
}

#[test]
fn a_script_with_nothing_before_it() {
    // `^2` at the start has no base: an attach node holding only its script
    let tex = "^2 x";
    let c = math(tex);
    let a = attach_at(&c, 0);
    assert_eq!(shape(tex, &c, a, true), r#"ItemAttachComponent"^2"[TokenCaret"^" Char"2"]"#);
    // `{}^2_i`: the empty group is the nucleus
    let tex = "{}^2_i x";
    let c = math(tex);
    let a = attach_at(&c, 0);
    assert_eq!(shape(tex, &c, a, true), concat!(
            r#"ItemAttachComponent"{}^2_i"[ClauseArgument"{}^2"[ItemAttachComponent"{}^2"[ClauseArgument"{}"[ItemCurly"{}"] "#,
            r#"TokenCaret"^" Char"2"]] TokenUnderscore"_" Char"i"]"#
        ));
}

/// Each drawn item's source text and node kind.
fn items(tex: &str) -> Vec<(&str, &'static str)> {
    let c = math(tex);
    c.items
        .iter()
        .map(|it| {
            let (s, e) = it.source;
            let kind = if it.node == NONE { "none" } else { c.syntax[it.node as usize].kind };
            (if s == NONE { "?" } else { &tex[s as usize..e as usize] }, kind)
        })
        .collect()
}

#[test]
fn an_item_of_a_text_run_carries_its_own_characters() {
    let tex = r"\text{Hello world}";
    let got = items(tex);
    let want: Vec<(&str, &str)> = "Helloworld".chars().map(|c| (&tex[tex.find(c).unwrap()..][..1], "Char")).collect();
    assert_eq!(got, want);
    // the ranges are the characters', in order
    let c = math(tex);
    let w = nth(tex, "world", 0).0;
    assert_eq!(c.items[5].source, (w, w + 1));
    // a ligature's item covers the characters it sets, under their word
    assert_eq!(items(r"\text{office}"), vec![("o", "Char"), ("ffi", "TokenWord"), ("c", "Char"), ("e", "Char")]);
    // TeX's quote ligatures: `` is one character in the output
    assert_eq!(items(r"\text{``a}"), vec![("``", "TokenWord"), ("a", "Char")]);
    // and '' one character whose node spans both apostrophes
    assert_eq!(items(r"\text{a'' b}")[1], ("''", "TokenApostrophe"));
    // a run beside math
    assert_eq!(items(r"x \text{ if } y"), vec![("x", "Char"), ("i", "Char"), ("f", "Char"), ("y", "Char")]);
}

#[test]
fn a_script_at_the_start_of_a_cell_or_row_has_no_base() {
    for tex in [r"\begin{aligned} a & ^2 \end{aligned}", r"\begin{aligned} a \\ ^2 \end{aligned}"] {
        let c = math(tex);
        let at = tex.find('^').unwrap() as u32;
        let a = attach_at(&c, at);
        assert_eq!(shape(tex, &c, a, true), r#"ItemAttachComponent"^2"[TokenCaret"^" Char"2"]"#, "{tex}");
        assert_eq!(c.syntax[c.syntax[a as usize].parent as usize].kind, "ItemEnv");
    }
    // set in the new row, not as a's superscript
    let tex = r"\begin{aligned} a \\ ^2 \end{aligned}";
    let c = math(tex);
    let (a, two) = (&c.items[0], &c.items[1]);
    assert!(two.transform[5] < a.transform[5] - 0.5, "{:?} {:?}", a.transform, two.transform);
}
