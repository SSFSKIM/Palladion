//! An item's outline is free of position (K3.h): a glyph's is in the glyph's own em, a
//! shape's and an assembly's at their own size, and the item's transform places it, so
//! equal marks are one outline entry wherever they stand. Strings composed for the check.
use palladion_typeset::{Batch, Content, Output, Request, typeset_batch};

fn one(tex: &str) -> (Batch, Content) {
    let b = typeset_batch(&[Request::Math(tex)]);
    let c = match &b.results[0] {
        Ok(Output::Content(c)) => c.clone(),
        other => panic!("{tex}: {other:?}"),
    };
    (b, c)
}

/// The outline indices of the items that are rules, or assemblies (no glyph id, not a
/// rule), in item order.
fn marks(b: &Batch, c: &Content, rule: bool) -> Vec<u32> {
    c.items.iter().filter(|i| i.rule == rule && b.outlines[i.outline as usize].glyph.is_none()).map(|i| i.outline).collect()
}

#[test]
fn equal_fraction_bars_in_two_places_are_one_outline() {
    let (b, c) = one(r"\frac{a}{b} + x^{2} \frac{a}{b} \qquad \frac{a}{b}");
    let bars = marks(&b, &c, true);
    assert_eq!(bars.len(), 3);
    assert!(bars.iter().all(|&o| o == bars[0]), "{bars:?}");
    // placed by their transforms, at three places
    let xs: Vec<f32> = c.items.iter().filter(|i| i.rule).map(|i| i.transform[4]).collect();
    assert!(xs[0] < xs[1] && xs[1] < xs[2], "{xs:?}");
}

#[test]
fn equal_radical_bars_in_two_places_are_one_outline() {
    let (b, c) = one(r"\sqrt{x} + y \sqrt{x} \quad \sqrt{x}");
    let bars = marks(&b, &c, true);
    assert_eq!(bars.len(), 3);
    assert!(bars.iter().all(|&o| o == bars[0]), "{bars:?}");
}

#[test]
fn bars_of_different_length_are_different_outlines() {
    let (b, c) = one(r"\frac{a}{b} + \frac{abc}{d}");
    let bars = marks(&b, &c, true);
    assert_eq!(bars.len(), 2);
    assert_ne!(bars[0], bars[1]);
    assert_ne!(b.outlines[bars[0] as usize].path, b.outlines[bars[1] as usize].path);
}

#[test]
fn equal_assemblies_in_two_places_are_one_outline() {
    let tall = r"\frac{\frac{\frac{a}{b}}{\frac{c}{d}}}{\frac{\frac{a}{b}}{\frac{c}{d}}}";
    let (b, c) = one(&format!(r"\left( {tall} \right) + \hspace{{100em}} \left( {tall} \right)"));
    let parens = marks(&b, &c, false);
    assert_eq!(parens.len(), 4);
    assert_eq!(parens[0], parens[2], "the left parentheses");
    assert_eq!(parens[1], parens[3], "the right parentheses");
    assert_ne!(parens[0], parens[1]);
    let (b, c) = one(r"\overrightarrow{AB} + \overrightarrow{AB}");
    let arrows = marks(&b, &c, false);
    assert_eq!(arrows.len(), 2);
    assert_eq!(arrows[0], arrows[1]);
}

#[test]
fn equal_marks_across_a_batch_are_one_outline() {
    let b = typeset_batch(&[Request::Math(r"\frac{a}{b}"), Request::Math(r"x = \frac{a}{b} + 1")]);
    let bar = |k: usize| match &b.results[k] {
        Ok(Output::Content(c)) => c.items.iter().find(|i| i.rule).unwrap().outline,
        other => panic!("{other:?}"),
    };
    assert_eq!(bar(0), bar(1));
}

#[test]
fn a_rules_origin_is_its_left_end_on_its_centre_line() {
    for tex in [r"\frac{a}{b}", r"x + \sqrt{y}", r"\overline{ab}", r"a^{\frac{1}{2}}"] {
        let (_, c) = one(tex);
        let rule = c.items.iter().find(|i| i.rule).expect(tex);
        let [x0, y0, _, y1] = rule.ink;
        let (e, f) = (rule.transform[4], rule.transform[5]);
        assert!((x0 - e).abs() < 1e-5, "{tex}: left end {x0} at origin {e}");
        assert!(((y0 + y1) / 2.0 - f).abs() < 1e-5, "{tex}: centre {} at origin {f}", (y0 + y1) / 2.0);
    }
    // a background's origin is its top-left corner
    let (_, c) = one(r"\colorbox{red}{x}");
    let bg = c.items.iter().find(|i| i.rule).unwrap();
    assert!((bg.ink[0] - bg.transform[4]).abs() < 1e-5 && (bg.ink[3] - bg.transform[5]).abs() < 1e-5, "{:?} {:?}", bg.ink, bg.transform);
}

#[test]
fn the_same_shape_at_two_sizes_is_two_outlines() {
    // a script's fraction bar is thinner and shorter: size is part of a shape's outline
    let (b, c) = one(r"\frac{a}{b} + x^{\frac{a}{b}}");
    let bars = marks(&b, &c, true);
    assert_eq!(bars.len(), 2);
    assert_ne!(bars[0], bars[1]);
}
