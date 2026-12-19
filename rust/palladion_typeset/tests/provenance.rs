//! What a math result reports about its source (contract Y6, K3.f): where a script
//! attaches, the range of each item a text run sets, and the items no source token makes.
//! Every string here was written for the mechanism it checks.
mod common;
use common::corpus_tool;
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
fn a_script_or_prime_with_nothing_before_it_in_its_list_has_no_base() {
    // (string, where the baseless attach starts, the kind of its parent)
    for (tex, at, parent) in [
        ("{^2 x}", 1, "ItemCurly"),
        (r"\left( ^2 x \right)", 7, "ItemLR"),
        (r"\begin{matrix} ^2 x \end{matrix}", 15, "ItemEnv"),
    ] {
        let c = math(tex);
        let a = attach_at(&c, at);
        let kids: Vec<&str> = children(&c, a).iter().map(|&k| c.syntax[k as usize].kind).collect();
        assert!(!kids.contains(&"ClauseArgument"), "{tex}: {kids:?}");
        assert_eq!(c.syntax[c.syntax[a as usize].parent as usize].kind, parent, "{tex}");
    }
    // an empty group is a node and typesets nothing: `{}^2 x` sets two items, as `^2 x`
    assert_eq!(math("{}^2 x").items.len(), 2);
    assert_eq!(math("{}^2_i x").items.len(), 3);
    // a script after a spacing command attaches to it, as TeX attaches one to a kern
    let tex = r"a \, ^2 x";
    let c = math(tex);
    let a = attach_at(&c, 2);
    assert_eq!(shape(tex, &c, a, true), r#"ItemAttachComponent"\\, ^2"[ClauseArgument"\\, "[ItemCmd"\\,"[ClauseCommandName"\\,"]] TokenCaret"^" Char"2"]"#);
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

/// The items a selection by source range takes: those whose range lies inside it.
fn select(c: &Content, (s, e): (u32, u32)) -> Vec<usize> {
    (0..c.items.len()).filter(|&i| s <= c.items[i].source.0 && c.items[i].source.1 <= e).collect()
}

#[test]
fn a_selection_by_range_finds_the_words_and_characters_of_a_run() {
    let tex = r"\text{Hello world}";
    let c = math(tex);
    assert_eq!(select(&c, nth(tex, "world", 0)), vec![5, 6, 7, 8, 9], "a word inside a run of several");
    assert_eq!(select(&c, nth(tex, "r", 0)), vec![7], "a character inside a word");
    assert_eq!(select(&c, nth(tex, "Hello", 0)), vec![0, 1, 2, 3, 4]);
    // A ligature carries its whole cluster: a selection that cuts it does not hold it
    // (`of` in `office` takes the o alone; `ffi` is one item over three characters).
    let tex = r"\text{office}";
    let c = math(tex);
    assert_eq!(select(&c, nth(tex, "of", 0)), vec![0]);
    assert_eq!(select(&c, nth(tex, "ffic", 0)), vec![1, 2]);
    assert_eq!(c.items[1].source, nth(tex, "ffi", 0));
}

#[test]
fn the_pieces_a_command_adds_carry_the_commands_range() {
    // \pmod{n} adds a quad, parentheses and `mod`; \neq the slash and the equals sign it
    // is made of, \notin its slash and \in; \not is its slash; \boxed adds a frame;
    // \xcancel its two strokes
    for (tex, cmd, extra) in [
        (r"a \pmod{n}", r"\pmod{n}", 5),
        (r"a \neq b", r"\neq", 2),
        (r"a \notin b", r"\notin", 2),
        (r"a \not= b", r"\not", 1),
        (r"\boxed{x} + \boxed{y}", r"\boxed{x}", 1),
        (r"\xcancel{x}", r"\xcancel{x}", 2),
    ] {
        let c = math(tex);
        let range = nth(tex, cmd, 0);
        let pieces: Vec<_> = c.items.iter().filter(|i| i.source == range).collect();
        assert_eq!(pieces.len(), extra, "{tex}: {:?}", c.items);
        for p in pieces {
            assert_eq!(c.syntax[p.node as usize].kind, "ItemCmd", "{tex}");
        }
        assert!(c.items.iter().all(|i| i.node != NONE && i.source.0 != NONE), "{tex}: {:?}", c.items);
    }
    // each \boxed's frame is its own
    let tex = r"\boxed{x} + \boxed{y}";
    let c = math(tex);
    let frames: Vec<_> = c.items.iter().filter(|i| i.rule).map(|i| i.source).collect();
    assert_eq!(frames, vec![nth(tex, r"\boxed{x}", 0), nth(tex, r"\boxed{y}", 0)]);
}

#[test]
fn a_piece_whose_innermost_known_ancestor_is_the_root_stays_unknown() {
    // \pmod's pieces come from its definition, which both uses share: the innermost node
    // known to hold them holds both uses. At the root, they stay unknown.
    let tex = r"a \pmod{n} + b \pmod{m}";
    let c = math(tex);
    let unknown = c.items.iter().filter(|i| i.node == NONE && i.source == (NONE, NONE)).count();
    assert_eq!(unknown, 10, "{:?}", c.items);
    // inside a group, the group holds them
    let tex = r"{a \pmod{n} + b \pmod{m}}";
    let c = math(tex);
    let held: Vec<_> = c.items.iter().filter(|i| i.source == (0, tex.len() as u32)).collect();
    assert_eq!(held.len(), 10);
    assert!(held.iter().all(|i| c.syntax[i.node as usize].kind == "ItemCurly"));
    assert!(c.items.iter().all(|i| i.node != NONE));
}

#[test]
fn a_prime_opening_its_list_is_a_node_set_on_the_baseline() {
    // `'x`: a TokenApostrophe of the list, at text size on the baseline; `{}'x` attaches a
    // raised script-size prime to the empty group, as TeX sets `'` (C1's clause)
    let c = math("'x");
    let p = c.items[0].node;
    assert_eq!(c.syntax[p as usize].kind, "TokenApostrophe");
    assert_eq!(c.syntax[c.syntax[p as usize].parent as usize].kind, "ScopeRoot");
    assert!(c.items[0].transform[5].abs() < 1e-6 && (c.items[0].transform[0] - 1.0).abs() < 1e-6);
    let c = math("{}'x");
    let p = c.items[0].node;
    assert_eq!(c.syntax[c.syntax[p as usize].parent as usize].kind, "ItemAttachComponent");
    assert!(c.items[0].transform[5] > 0.2 && c.items[0].transform[0] < 0.8, "{:?}", c.items[0].transform);
}

#[test]
fn a_symbol_passed_alone_as_an_argument_carries_its_command() {
    for (tex, cmd) in [(r"\overset{A}{\le} b", r"\le"), (r"\not\Rightarrow", r"\Rightarrow")] {
        let c = math(tex);
        let range = nth(tex, cmd, 0);
        let n = c.items.iter().filter(|i| i.source == range).count();
        assert_eq!(n, 1, "{tex}: {:?}", c.items);
        assert!(c.items.iter().all(|i| i.node != NONE), "{tex}");
    }
}

#[test]
fn an_items_range_lies_in_its_nodes() {
    // whatever the macros: a known range of an item lies within its node's known range
    for tex in [
        r"\newcommand{\bx}[1]{\boxed{#1}}\bx{x}",
        r"\newcommand{\nt}[1]{\not#1}a \nt= b",
        r"\newcommand{\cat}[3]{\text{#2#1#3}}\cat{f}{f}{i}",
        r"\newcommand{\w}{\text{office}}\w",
        r"\newcommand{\f}[1]{\frac{#1}{2}}\f{a} + \sqrt{\f{b}}",
        r"\text{office's}",
    ] {
        let c = math(tex);
        for it in &c.items {
            if it.node != NONE && it.source.0 != NONE {
                let n = &c.syntax[it.node as usize];
                assert!(n.start == NONE || (n.start <= it.source.0 && it.source.1 <= n.end), "{tex}: {it:?} names {n:?}");
            }
        }
    }
}

#[test]
fn a_ligature_names_a_node_that_holds_it() {
    // a possessive's apostrophe splits the run into atoms; the ligature's node holds its
    // characters all the same
    let tex = r"\text{office's}";
    let c = math(tex);
    let ffi = c.items.iter().find(|i| i.source != (NONE, NONE) && &tex[i.source.0 as usize..i.source.1 as usize] == "ffi").expect("ffi");
    let n = &c.syntax[ffi.node as usize];
    assert!(&tex[n.start as usize..n.end as usize] != "e" && n.start <= ffi.source.0 && ffi.source.1 <= n.end, "{n:?}");
    // characters a macro put out of source order have no range that holds just them: the
    // ligature names their run, whose range is unknown
    let c = math(r"\newcommand{\cat}[3]{\text{#2#1#3}}\cat{f}{f}{i}");
    assert_eq!(c.items.len(), 1);
    assert_eq!(c.items[0].source, (NONE, NONE));
    assert_eq!(c.syntax[c.items[0].node as usize].kind, "ItemText");
    // in order themselves, but on a run the macro reordered: the run's unknown range
    let c = math(r"\newcommand{\cat}[3]{\text{#2#3#1}}\cat{x}{f}{i}");
    let fi = c.items.iter().find(|i| i.node != NONE && c.syntax[i.node as usize].kind == "ItemText").expect("the fi ligature");
    assert_eq!(fi.source, (NONE, NONE));
}

#[test]
fn a_command_helper_of_any_shape_owns_its_marks() {
    // \colorbox's entry is a glob-shaped command; its background is the command's
    let tex = r"a + \colorbox{red}{x}";
    let c = math(tex);
    let bg = c.items.iter().find(|i| i.rule).expect("a background");
    assert_eq!(bg.source, nth(tex, r"\colorbox{red}{x}", 0));
}

#[test]
fn the_tools_items_keep_a_known_node_beside_an_unknown_range() {
    // a mark on a macro's reordered node names the node with an unknown range; the
    // corpus tool prints both as they are, in both lists, neither filled from the other
    use std::io::Write;
    use std::process::{Command, Stdio};
    let cases = [r"\newcommand{\fr}[2]{\frac{#2}{#1}}\fr{a}{b}", r"\newcommand{\bx}[1]{\boxed{#1}}\bx{x}"];
    let mut child = Command::new(corpus_tool())
        .arg("items")
        .stdin(Stdio::piped())
        .stdout(Stdio::piped())
        .spawn()
        .expect("runs");
    let mut input = String::new();
    for tex in cases {
        input += &serde_json::json!({ "id": 0, "tex": tex }).to_string();
        input.push('\n');
    }
    child.stdin.take().unwrap().write_all(input.as_bytes()).unwrap();
    let out = child.wait_with_output().unwrap();
    assert!(out.status.success());
    let lines: Vec<serde_json::Value> = String::from_utf8(out.stdout).unwrap().lines().map(|l| serde_json::from_str(l).unwrap()).collect();
    assert_eq!(lines.len(), cases.len());
    for (tex, rec) in cases.iter().zip(&lines) {
        let c = math(tex);
        let mark = c.items.iter().position(|i| i.rule).expect("a mark");
        assert_ne!(c.items[mark].node, NONE, "{tex}");
        assert_eq!(c.items[mark].source, (NONE, NONE), "{tex}");
        for list in ["items", "all_items"] {
            let marks: Vec<_> = rec[list].as_array().unwrap().iter().filter(|i| i["rule"] == true).collect();
            assert_eq!(marks.len(), 1, "{tex} {list}");
            let m = marks[0];
            assert!(m["s0"].is_null() && m["s1"].is_null(), "{tex} {list}: {m}");
            assert_eq!(m["node"], c.items[mark].node, "{tex} {list}: {m}");
            assert_eq!(m["kind"], "ItemCmd", "{tex} {list}: {m}");
        }
    }
}

/// The source each glyph assembly of `tex` names (an item with no glyph id and the rule
/// flag clear), in item order.
fn assembled(tex: &str) -> Vec<&str> {
    let b = typeset_batch(&[Request::Math(tex)]);
    let Ok(Output::Content(c)) = &b.results[0] else { panic!("{tex}") };
    c.items
        .iter()
        .filter(|i| !i.rule && b.outlines[i.outline as usize].glyph.is_none())
        .map(|i| {
            assert_ne!(i.source.0, NONE, "{tex}: an assembly with no source");
            &tex[i.source.0 as usize..i.source.1 as usize]
        })
        .collect()
}

const TALL: &str = r"\frac{\frac{\frac{a}{b}}{\frac{c}{d}}}{\frac{\frac{a}{b}}{\frac{c}{d}}}";

// One item per assembly, with the range its parts carried, never a wider one.

#[test]
fn a_stretched_left_delimiter_keeps_its_tokens_range() {
    assert_eq!(assembled(&format!(r"\left( {TALL} \right)")), vec!["(", ")"]);
    assert_eq!(assembled(&format!(r"x + \left\lfloor {TALL} \right\rfloor")), vec![r"\lfloor", r"\rfloor"]);
    // a delimiter at its natural size is a glyph, not an assembly
    assert!(assembled(r"\left( x \right)").is_empty());
}

#[test]
fn a_stretched_pmatrix_fence_keeps_the_environments_range() {
    let env = r"\begin{pmatrix} a \\ b \\ c \\ d \end{pmatrix}";
    assert_eq!(assembled(&format!("y = {env}")), vec![env, env]);
}

#[test]
fn a_stretched_over_arrow_keeps_its_commands_range() {
    assert_eq!(assembled(r"a + \overrightarrow{ABCDEF}"), vec![r"\overrightarrow{ABCDEF}"]);
    assert_eq!(assembled(r"\xrightarrow{abcdef}"), vec![r"\xrightarrow{abcdef}"]);
}
