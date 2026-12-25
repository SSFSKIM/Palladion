//! What the import promises: names on the right nodes, definitions shared and edited in one place, and a
//! report of everything left behind.
use kurbo::{Affine, Point, Rect, Shape as _};
use palladion_vector::svg::{Document, Ends, Fonts, Import, Kind, NodeId, Paint, Ramp, Unit, Use, import};

const HEAD: &str = r#"<svg xmlns="http://www.w3.org/2000/svg" xmlns:xlink="http://www.w3.org/1999/xlink"
 xmlns:inkscape="http://www.inkscape.org/namespaces/inkscape" width="100" height="100">"#;

fn read(body: &str) -> Import {
    import(format!("{HEAD}{body}</svg>").as_bytes(), &Fonts::new([])).unwrap()
}

fn node(doc: &Document, id: &str) -> NodeId {
    doc.find(id).unwrap_or_else(|| panic!("no node {id}"))
}

fn fill(doc: &Document, id: &str) -> Use {
    match &doc.nodes[node(doc, id)].kind {
        Kind::Path(p) => match p.fill.as_ref().unwrap().paint {
            Paint::Server(u) => u,
            c => panic!("{id} has {c:?}"),
        },
        k => panic!("{id} is {k:?}"),
    }
}

/// A linear gradient as its user sees it.
fn look(doc: &Document, id: &str) -> (Point, Point, Ramp) {
    let u = fill(doc, id);
    let Kind::Gradient(g) = &doc.nodes[u.node].kind else { panic!() };
    let Ends::Linear(a, b) = g.ends else { panic!() };
    let map = doc.gradient_map(&u, node(doc, id)).unwrap();
    (map * a, map * b, doc.ramp(u.node))
}

fn reports(i: &Import) -> Vec<String> {
    i.reports.iter().map(|r| format!("{} {}: {} {:?}", r.code, r.name, r.text, r.lines)).collect()
}

const GRADIENTS: &str = r##"
<linearGradient id="a"><stop id="s" offset="0" stop-color="#f00"/><stop offset="1" stop-color="#00f"/></linearGradient>
<linearGradient id="b" xlink:href="#a" x1="0" y1="0" x2="0" y2="50" gradientUnits="userSpaceOnUse"/>
<linearGradient id="one"><stop id="only" offset="0.5" stop-color="#0f0" stop-opacity="0.5"/></linearGradient>
<linearGradient id="other"><stop offset="0" stop-color="#111"/><stop offset="1" stop-color="#222"/></linearGradient>
<rect id="wide" width="80" height="10" fill="url(#a)"/>
<rect id="tall" x="10" y="20" width="10" height="40" fill="url(#a)"/>
<rect id="through" width="10" height="10" fill="url(#b)"/>
<rect id="single" width="10" height="10" fill="url(#one)" fill-opacity="0.5"/>
<rect id="apart" width="10" height="10" fill="url(#other)"/>"##;

#[test]
fn a_definition_is_one_node_for_all_its_users() {
    let i = read(GRADIENTS);
    let doc = &i.document;
    assert_eq!(fill(doc, "wide"), fill(doc, "tall"));
    assert_eq!(fill(doc, "wide").unit, Unit::Box);
    let id = |n: NodeId| doc.nodes[n].source.as_ref().unwrap().id.clone().unwrap();
    assert_eq!(id(fill(doc, "wide").node), "a");
    assert_eq!(id(fill(doc, "through").node), "b");
    let (a, b, _) = look(doc, "wide");
    assert_eq!((a, b), (Point::new(0.0, 0.0), Point::new(80.0, 0.0)));
    let (a, b, _) = look(doc, "tall");
    assert_eq!((a, b), (Point::new(10.0, 20.0), Point::new(20.0, 20.0)));
    assert!(i.reports.is_empty(), "{:?}", i.reports);
}

#[test]
fn a_moved_stop_reaches_its_users_and_no_others() {
    let before = read(GRADIENTS).document;
    let named = |doc: &Document, id: &str| {
        (0..doc.nodes.len())
            .find(|&n| doc.nodes[n].source.as_ref().and_then(|s| s.id.as_deref()) == Some(id))
            .unwrap()
    };
    let mut doc = before.clone();
    let s = named(&doc, "s");
    let Kind::Stop(stop) = &mut doc.nodes[s].kind else { panic!() };
    stop.offset = 0.25;
    for id in ["wide", "tall", "through"] {
        assert_eq!(look(&doc, id).2[0].offset, 0.25, "{id}");
        assert_eq!((look(&doc, id).0, look(&doc, id).1), (look(&before, id).0, look(&before, id).1));
    }
    for id in ["single", "apart"] {
        assert_eq!(look(&doc, id), look(&before, id));
    }

    // One stop paints as a color, and is still a stop: a second one makes a gradient of it.
    let mut doc = before.clone();
    let only = named(&doc, "only");
    let Kind::Stop(stop) = &mut doc.nodes[only].kind else { panic!() };
    assert_eq!((stop.offset, stop.opacity), (0.5, 0.5));
    stop.color.r = 9;
    assert_eq!(look(&doc, "single").2[0].color.r, 9);
    let Kind::Path(p) = &doc.nodes[node(&doc, "single")].kind else { panic!() };
    assert_eq!(p.fill.as_ref().unwrap().opacity, 0.5);
    assert_eq!(look(&doc, "wide"), look(&before, "wide"));
}

#[test]
fn a_resized_user_changes_its_own_mapping_only() {
    let before = read(GRADIENTS).document;
    let mut doc = before.clone();
    let wide = node(&doc, "wide");
    let Kind::Path(p) = &mut doc.nodes[wide].kind else { panic!() };
    p.outline = Rect::new(0.0, 0.0, 40.0, 10.0).to_path(0.1);
    assert_eq!(look(&doc, "wide").1, Point::new(40.0, 0.0));
    assert_eq!(look(&doc, "tall"), look(&before, "tall"));
}

#[test]
fn nodes_carry_the_names_of_their_elements() {
    let doc = read(
        r##"
<g id="body" class="one two" inkscape:groupmode="layer" inkscape:label="Body">
  <g id="arm" transform="translate(5 0)"><path id="hand" class="skin" d="M0 0H10V10Z" transform="scale(2)" opacity="0.5"/></g>
  <use id="copy" xlink:href="#arm" x="20"/>
  <g data-name="Left leg"><rect width="5" height="5"/></g>
</g>"##,
    )
    .document;
    let source = |n: NodeId| doc.nodes[n].source.clone().unwrap();
    let body = source(node(&doc, "body"));
    assert_eq!((body.classes, body.label, body.layer), (vec!["one".into(), "two".into()], Some("Body".into()), true));
    // An element's transform and opacity stand on its own node, not on one around it.
    let hand = &doc.nodes[node(&doc, "hand")];
    assert!(matches!(hand.kind, Kind::Path(_)));
    assert_eq!((hand.place, hand.opacity, hand.source.as_ref().unwrap().line), (Affine::scale(2.0), 0.5, 4));
    // The copy has the same names below its own.
    let under: Vec<_> = doc
        .descendants(node(&doc, "copy"))
        .into_iter()
        .filter_map(|n| doc.nodes[n].source.as_ref()?.id.clone())
        .collect();
    assert_eq!(under, ["copy", "arm", "hand"]);
    let labels = doc.nodes.iter().filter_map(|n| n.source.as_ref()?.label.clone()).collect::<Vec<_>>();
    assert_eq!(labels, ["Body", "Left leg"]);
}

#[test]
fn clips_masks_and_patterns_keep_both_mappings() {
    let doc = read(
        r##"
<clipPath id="c" clipPathUnits="objectBoundingBox" transform="translate(1 0)"><circle r=".5" transform="translate(.5 .5)"/></clipPath>
<mask id="m" maskContentUnits="objectBoundingBox" mask-type="alpha"><rect width="1" height="1"/></mask>
<pattern id="p" width="0.5" height="4" patternUnits="userSpaceOnUse" viewBox="0 0 1 1" patternTransform="scale(3)"><rect width="1" height="1"/></pattern>
<g id="g" clip-path="url(#c)"><rect id="r" x="10" y="10" width="20" height="40" fill="url(#p)" mask="url(#m)"/></g>"##,
    )
    .document;
    let g = node(&doc, "g");
    let u = doc.nodes[g].clip.unwrap();
    assert_eq!((u.unit, u.place), (Unit::Box, Affine::translate((1.0, 0.0))));
    let region = doc.clip_region(&doc.clips(&u, g)).unwrap().unwrap();
    let b = region.path.bounding_box();
    assert!((b.x0 - 11.0).abs() < 1e-3 && (b.y1 - 50.0).abs() < 1e-3, "{b}");
    let r = node(&doc, "r");
    let u = doc.nodes[r].mask.unwrap();
    assert_eq!((u.unit, u.content), (Unit::Box, Unit::Box));
    let [(_, region, content)] = doc.masks(&u, r).unwrap()[..] else { panic!() };
    assert_eq!(region, Rect::new(8.0, 6.0, 32.0, 54.0));
    assert_eq!(content, Affine::new([20.0, 0.0, 0.0, 40.0, 10.0, 10.0]));
    let (tile, place, content) = doc.pattern_in(&fill(&doc, "r"), r).unwrap();
    assert_eq!((tile, place), (Rect::new(0.0, 0.0, 0.5, 4.0), Affine::scale(3.0)));
    assert_eq!(content, Affine::new([0.5, 0.0, 0.0, 0.5, 0.0, 1.75]));
}

#[test]
fn a_clip_of_clips_is_one_region() {
    let doc = read(
        r##"
<clipPath id="outer"><rect x="0" width="30" height="10"/></clipPath>
<clipPath id="half"><rect x="0" width="10" height="5"/></clipPath>
<clipPath id="c" clip-path="url(#outer)"><rect x="0" width="10" height="10" clip-path="url(#half)"/><rect x="20" width="20" height="10"/></clipPath>
<rect id="r" width="100" height="100" clip-path="url(#c)"/>"##,
    )
    .document;
    let r = node(&doc, "r");
    let clips = doc.clips(&doc.nodes[r].clip.unwrap(), r);
    assert_eq!(clips.len(), 2);
    let region = doc.clip_region(&clips).unwrap().unwrap();
    // 10 by 5, and 10 by 10 of the second rectangle.
    assert!((region.path.area() - 150.0).abs() < 1e-6, "{}", region.path.area());
}

#[test]
fn a_clip_isolates_what_blends_in_it() {
    let doc = read(
        r##"<clipPath id="c"><rect width="9" height="9"/></clipPath>
<g id="blends" clip-path="url(#c)"><g><rect width="9" height="9" style="mix-blend-mode:screen"/></g></g>
<g id="plain" clip-path="url(#c)"><rect width="9" height="9"/></g>"##,
    )
    .document;
    assert_eq!(["blends", "plain"].map(|id| doc.nodes[node(&doc, id)].isolate), [true, false]);
}

#[test]
fn a_filter_is_a_record_with_its_users_lengths() {
    use palladion_vector::svg::filter::Primitive;
    let doc = read(
        r##"
<filter id="f" primitiveUnits="objectBoundingBox"><feGaussianBlur stdDeviation="0.1 0.2"/><feOffset dx="0.5"/></filter>
<rect id="r" x="10" width="20" height="10" filter="url(#f) blur(3px)"/>"##,
    )
    .document;
    let r = node(&doc, "r");
    let filters: Vec<_> = doc.nodes[r].filters.iter().map(|u| doc.filter_in(u, r).unwrap()).collect();
    assert_eq!(filters.len(), 2);
    assert_eq!(filters[0].region, Rect::new(8.0, -1.0, 32.0, 11.0));
    let Primitive::GaussianBlur(b) = &filters[0].primitives[0].primitive else { panic!() };
    assert_eq!((b.std_dev_x, b.std_dev_y), (2.0, 2.0));
    let Primitive::Offset(o) = &filters[0].primitives[1].primitive else { panic!() };
    assert_eq!((o.dx, o.dy), (10.0, 0.0));
    let Primitive::GaussianBlur(b) = &filters[1].primitives[0].primitive else { panic!() };
    assert_eq!(b.std_dev_x, 3.0);
}

#[test]
fn what_is_left_behind_is_reported() {
    let i = read(
        r##"
<style>.a { fill: red; wibble: 3 } .b:hover { fill: blue } @media print { .a { fill: blue } }</style>
<rect id="r" class="a" width="10" height="10" stroke="red" stroke-width="wide" d3="4"/>
<rect width="10" height="10" fill="url(#gone)" clip-path="url(#r)" filter="url(other.svg#f)"/>
<image width="10" height="10" xlink:href="photo.png"/>
<foreignObject width="10" height="10"/>
<animate attributeName="x"/>
<g display="none"><blink/></g>
<defs><blink/></defs>
<g style="fill:red;3: 4;stroke:blue"><rect width="10" height="10" fill="nocolor"/></g>
<g id="r"/>"##,
    );
    let expected = [
        "SVG_ID_REPEATED id: #r [12]",
        "SVG_NOT_DRAWN image: an image that is not in the file, or in no known format [6]",
        "SVG_REFERENCE_EXTERNAL filter: other.svg#f [5]",
        "SVG_REFERENCE_EXTERNAL href: photo.png [6]",
        "SVG_REFERENCE_MISSING clip-path: #r is a <rect> [5]",
        "SVG_REFERENCE_MISSING fill: #gone [5]",
        "SVG_UNSUPPORTED @media: @media print [3]",
        "SVG_UNSUPPORTED animate: an element [8]",
        "SVG_UNSUPPORTED d3: 4 [4]",
        "SVG_UNSUPPORTED foreignObject: an element [7]",
        "SVG_UNSUPPORTED wibble: 3 [4]",
        "SVG_VALUE_INVALID fill: nocolor [11]",
        "SVG_VALUE_INVALID filter: url(other.svg#f) (expected '#' not 'o' at position 5) [5]",
        "SVG_VALUE_INVALID stroke-width: wide [4]",
        "SVG_VALUE_INVALID style: not read from 3: 4;stroke:blue [11]",
    ];
    assert_eq!(reports(&i), expected);
}

#[test]
fn text_is_its_outlines_and_says_what_its_font_lacks() {
    let font = std::fs::read("../palladion_typeset/fonts/PalladionText-Regular.otf").unwrap();
    let text = r##"<text id="t" x="10" y="50" font-family="Wide Sans" fill="url(#g)">A\u{5b57}b</text>
<linearGradient id="g"><stop stop-color="red"/><stop offset="1" stop-color="blue"/></linearGradient>"##
        .replace("\\u{5b57}", "\u{5b57}");
    let i = import(format!("{HEAD}{text}</svg>").as_bytes(), &Fonts::new([font])).unwrap();
    assert_eq!(reports(&i), [
        "SVG_CHARACTER_MISSING \u{5b57}:  [2]",
        "SVG_FONT_SUBSTITUTED Wide Sans: set in Palladion Text, which may be wider or narrower [2]",
    ]);
    let doc = &i.document;
    let t = node(doc, "t");
    let Kind::Text(text) = &doc.nodes[t].kind else { panic!() };
    assert_eq!(text.string, "A\u{5b57}b");
    // Its outlines take the gradient over the whole text, not over each letter.
    let Kind::Path(p) = &doc.nodes[doc.nodes[t].children[0]].kind else { panic!() };
    let Some(Paint::Server(u)) = p.fill.as_ref().map(|f| f.paint) else { panic!() };
    assert_eq!((u.unit, u.frame), (Unit::Box, Some(text.bounds)));
}

/// A text set in the face it should have has the outlines of one that names that face.
#[test]
fn a_family_that_is_not_here_gives_way_to_its_own_kind() {
    const FILES: [&str; 12] = [
        "NotoSans-Bold.ttf", "NotoSans-BoldItalic.ttf", "NotoSans-Italic.ttf", "NotoSans-Regular.ttf",
        "NotoSansMath-Regular.ttf", "NotoSansMono-Bold.ttf", "NotoSansMono-Regular.ttf",
        "NotoSansSymbols2-Regular.ttf", "NotoSerif-Bold.ttf", "NotoSerif-Italic.ttf", "NotoSerif-Regular.ttf",
        "PalladionMath-Regular.otf",
    ];
    let own = palladion_vector::svg::FACES.map(|(_, file)| file.to_vec());
    let noto = FILES.map(|f| std::fs::read(format!("../palladion_typeset/fonts/{f}")).unwrap());
    let fonts = Fonts::new(own.into_iter().chain(noto));
    let set = |family: &str, more: &str, text: &str| {
        let style = format!(r#"x="10" y="50" font-size="20" font-family="{family}" {more}"#);
        let i = import(format!("{HEAD}<text id=\"t\" {style}>{text}</text></svg>").as_bytes(), &fonts).unwrap();
        let node = &i.document.nodes[node(&i.document, "t")];
        let outlines: Vec<String> = node.children.iter().map(|c| {
            let Kind::Path(p) = &i.document.nodes[*c].kind else { panic!() };
            p.outline.to_svg()
        }).collect();
        (outlines, reports(&i))
    };
    let (bold, slanted) = (r#"font-weight="bold""#, r#"font-style="italic""#);
    for (asked, more, here, plain) in [
        ("Arial", "", "Liberation Sans", ""),
        ("Helvetica-BoldOblique", "", "Liberation Sans", r#"font-weight="bold" font-style="italic""#),
        ("Times New Roman", "", "Liberation Serif", ""),
        ("TimesNewRomanPS-BoldMT", "", "Liberation Serif", bold),
        ("ArialMT", "", "Liberation Sans", ""),
        ("Nimbus Sans L", bold, "Liberation Sans", bold),
        ("Times-Roman", "", "Liberation Serif", ""),
        ("Courier New", "", "Liberation Mono", ""),
        ("Calibri", slanted, "Carlito", slanted),
        ("Calibri-Bold", "", "Carlito", bold),
        ("Cambria", "", "Caladea", ""),
        ("Cambria Math", "", "Caladea", ""),
        ("Bitstream Vera Sans", "", "DejaVu Sans", ""),
        ("Bitstream Vera Sans Mono", "", "DejaVu Sans Mono", ""),
        ("BitstreamVeraSansMono-Oblique", "", "DejaVu Sans Mono", slanted),
        ("Menlo", "", "DejaVu Sans Mono", ""),
        ("Arial, serif", "", "Liberation Sans", ""),
    ] {
        let first = asked.split(',').next().unwrap();
        assert_eq!(set(asked, more, "Rag 1").0, set(here, plain, "Rag 1").0, "{asked}");
        assert_eq!(set(asked, more, "Rag 1").1, [format!("SVG_FONT_SUBSTITUTED {first}: set in {here}, which is as wide [2]")]);
    }
    for (asked, more, here, plain) in [
        ("Verdana", "", "DejaVu Sans", ""),
        ("Arial Black", "", "DejaVu Sans", bold),
        // Families of their own, whatever their names begin with, and a weight that isn't here.
        ("Arial Rounded MT Bold", "", "Liberation Sans", bold),
        ("Times Ten", "", "Liberation Serif", ""),
        ("Calibri Light", "", "Carlito", ""),
        ("NotoSans-LightItalic", "", "Noto Sans", slanted),
        ("DejaVuSans-Condensed", "", "Carlito", ""),
        ("Arial Narrow", "", "Carlito", ""),
        ("Helvetica-Condensed", "", "Carlito", ""),
        ("'Frutiger Neue 65'", "", "Liberation Sans", ""),
        ("GT Walsheim, sans-serif", "", "Liberation Sans", ""),
        ("Virgil, 'Segoe UI Emoji'", "", "Liberation Sans", ""),
        ("Georgia", "", "Caladea", ""),
        ("Palatino Linotype", bold, "Caladea", bold),
        ("Linux Libertine Display O", "", "Liberation Serif", ""),
        ("Bitstream Vera Serif", "", "Noto Serif", ""),
        ("Open Sans", "", "Noto Sans", ""),
        ("Microsoft Sans Serif", "", "Liberation Sans", ""),
        ("FrutigerLTStd-Bold", "", "Liberation Sans", bold),
        ("Helvetica Neue, Arial, sans-serif", "", "Liberation Sans", ""),
        ("Frutiger, Calibri, sans-serif", "", "Carlito", ""),
        ("Georgia, sans-serif", "", "Caladea", ""),
        ("Lucida Sans Unicode", "", "Noto Sans", ""),
        ("Monotype Corsiva", "", "Liberation Sans", ""),
        ("SFMono-Regular", "", "Liberation Mono", ""),
        ("sfmono", "", "Liberation Mono", ""),
        ("LMMono10-Regular", "", "Liberation Mono", ""),
        ("PTSerif-Regular", "", "Liberation Serif", ""),
        ("AGaramondPro-Regular", "", "Liberation Serif", ""),
        ("EBGaramond", "", "Liberation Serif", ""),
        ("LMRoman10-Regular", "", "Liberation Serif", ""),
        ("CMUSansSerif", "", "Liberation Sans", ""),
    ] {
        let (got, said) = set(asked, more, "Rag 1");
        assert_eq!(got, set(here, plain, "Rag 1").0, "{asked}");
        let first = asked.split(',').next().unwrap().trim_matches('\'');
        assert_eq!(said, [format!("SVG_FONT_SUBSTITUTED {first}: set in {here}, which may be wider or narrower [2]")]);
    }
    // What is asked for and here, by any case or by the name of a face, and a generic family, are no substitution.
    for (asked, here, plain) in [
        ("sans-serif", "Liberation Sans", ""), ("serif", "Liberation Serif", ""), ("monospace", "Liberation Mono", ""),
        ("NotoSans", "Noto Sans", ""), ("dejavusansmono", "DejaVu Sans Mono", ""), ("Frutiger, noto serif", "Noto Serif", ""),
        ("DejaVuSans-Bold", "DejaVu Sans", bold), ("DejaVuSans-Oblique", "DejaVu Sans", slanted),
        ("NotoSans-Bold", "Noto Sans", bold), ("NotoSerif-Bold", "Noto Serif", bold), ("Carlito-Bold", "Carlito", bold),
        ("NotoSans-Regular", "Noto Sans", ""), ("Noto Sans Bold", "Noto Sans", bold), ("Frutiger, Carlito-Bold", "Carlito", bold),
        ("LiberationMono-BoldItalic", "Liberation Mono", r#"font-weight="bold" font-style="italic""#),
    ] {
        let (got, said) = set(asked, "", "Rag 1");
        assert_eq!((got, said), (set(here, plain, "Rag 1").0, vec![]), "{asked}");
    }
    // Arabic, which only DejaVu's have; and what no face has is said, for each character.
    assert_eq!(set("Arial", "", "\u{633}\u{644}").0, set("DejaVu Sans", "", "\u{633}\u{644}").0);
    assert_eq!(set("sans-serif", "", "\u{5b57}").1, ["SVG_CHARACTER_MISSING \u{5b57}:  [2]"]);
    // A character its face lacks comes from the same faces as in text of a scene's own.
    for (family, more, c, from, theirs) in [
        ("Noto Serif", "", "\u{2212}", "Noto Sans", ""),
        ("Noto Serif", bold, "\u{2212}", "Noto Sans", bold),
        ("Noto Serif", slanted, "\u{2212}", "Noto Sans Mono", ""),
        ("Noto Sans", "", "\u{2264}", "Noto Sans Math", ""),
        ("Noto Sans", "", "\u{2211}", "Noto Sans Math", ""),
        ("Noto Sans", bold, "\u{2264}", "Noto Sans Mono", bold),
        ("Noto Sans", bold, "\u{2192}", "Noto Sans Math", ""),
        ("Noto Sans", "", "\u{2260}", "Noto Sans Math", ""),
        ("Noto Sans", "", "\u{2713}", "Noto Sans Symbols 2", ""),
        ("Noto Sans", "", "\u{2460}", "Palladion Math", ""),
    ] {
        assert_eq!(set(family, more, c).0, set(from, theirs, c).0, "{family} {more} {c}");
        // And it alone: the letters around it stay in their own.
        let shape = |family: &str, more: &str, text: &str| -> Vec<String> {
            let glyphs = set(family, more, text).0.concat();
            let contours = glyphs.split_inclusive('Z').map(|c| {
                let p = kurbo::BezPath::from_svg(c).unwrap();
                format!("{:.2}", p.bounding_box().size())
            });
            contours.collect()
        };
        let around = format!("Rag {c} 1");
        let want = [shape(family, more, "Rag"), shape(from, theirs, c), shape(family, more, "1")].concat();
        assert_eq!(shape(family, more, &around), want, "{family} {more} {around}");
    }
}

/// Two spans may differ in how many glyphs their fonts draw a letter and its marks with. A sign that another font
/// lends to text from right to left turns round with it.
#[test]
fn a_letter_of_several_glyphs_is_whole_in_each_span() {
    let dir = "../palladion_typeset/fonts";
    let files = ["NotoSans-Regular.ttf", "NotoSerif-Regular.ttf", "NotoSansMath-Regular.ttf", "PalladionMath-Regular.otf"];
    let mut files: Vec<_> = files.iter().map(|f| std::fs::read(format!("{dir}/{f}")).unwrap()).collect();
    files.push(std::fs::read("fonts/LiberationSans-Regular.ttf").unwrap());
    let fonts = Fonts::new(files);
    // Each contour, moved to its own corner.
    let set = |text: &str| -> Vec<Vec<kurbo::Vec2>> {
        if text.is_empty() {
            return vec![];
        }
        let text = format!(r#"<text id="t" x="10" y="50" font-size="20" font-family="Noto Sans">{text}</text>"#);
        let i = import(format!("{HEAD}{text}</svg>").as_bytes(), &fonts).unwrap();
        let node = &i.document.nodes[node(&i.document, "t")];
        let contours = node.children.iter().flat_map(|c| {
            let Kind::Path(p) = &i.document.nodes[*c].kind else { panic!() };
            let svg = p.outline.to_svg();
            let contours = svg.split_inclusive('Z').map(|c| {
                let p = kurbo::BezPath::from_svg(c).unwrap();
                let b = p.bounding_box();
                let to = p.segments().map(|s| kurbo::ParamCurve::end(&s) - b.origin());
                to.collect()
            });
            contours.collect::<Vec<_>>()
        });
        contours.collect()
    };
    let same = |a: Vec<Vec<kurbo::Vec2>>, b: [Vec<Vec<kurbo::Vec2>>; 3], what: String| {
        let b = b.concat();
        let near = |a: &Vec<kurbo::Vec2>, b: &Vec<kurbo::Vec2>| {
            a.len() == b.len() && a.iter().zip(b).all(|(a, b)| (*a - *b).hypot() < 1e-3)
        };
        assert!(a.len() == b.len() && a.iter().zip(&b).all(|(a, b)| near(a, b)), "{what}: {} and {}", a.len(), b.len());
    };
    let serif = |text: &str| set(&format!(r#"<tspan font-family="Noto Serif">{text}</tspan>"#));
    // Letters with their marks apart, and a sign one of the fonts puts together from two glyphs.
    for inner in ["nghi\u{323}", "e\u{302}\u{323}", "\u{2270}", "a\u{2260}b", "office"] {
        for (before, after) in [("", ""), ("abc ", ""), ("abc ", " xyz"), ("\u{2264}abc ", " xyz"), ("i\u{323} ", " i\u{323}")] {
            let all = set(&format!(r#"{before}<tspan font-family="Noto Serif">{inner}</tspan>{after}"#));
            same(all, [set(before), serif(inner), set(after)], format!("{before}|{inner}|{after}"));
        }
    }
    let hebrew = |text: &str| set(&format!(r#"<tspan font-family="Liberation Sans">{text}</tspan>"#));
    for (open, close) in [("\u{27e8}", "\u{27e9}"), ("\u{226a}", "\u{226b}")] {
        assert_ne!(set(open), set(close));
        let all = hebrew(&format!("\u{5d0}{open}\u{5d1}"));
        same(all, [hebrew("\u{5d1}"), set(close), hebrew("\u{5d0}")], open.to_string());
    }
}

/// A branch another program was to draw, content for another language, and an unknown feature.
#[test]
fn conditions_decide_what_is_drawn_and_say_so() {
    let i = read(
        r##"
<switch><title>t</title><foreignObject width="9" height="9"/><g requiredFeatures="http://www.w3.org/TR/SVG11/feature#Extensibility"/><g id="taken"><rect width="9" height="9" wibble="1"/></g><blink/></switch>
<g id="korean" systemLanguage="ko"><blink/></g>
<rect id="own" width="9" height="9" requiredFeatures="http://example.org/mine"/>
<switch><g systemLanguage="ko"><blink/></g><g id="english" systemLanguage="ko, en-GB"/></switch>"##,
    );
    let doc = &i.document;
    assert_eq!(["taken", "english", "korean", "own"].map(|id| doc.find(id).is_some()), [true, true, false, false]);
    let expected = [
        "SVG_NOT_DRAWN g: not drawn: it asks for a language, a feature or an extension that isn't there [4]",
        "SVG_NOT_DRAWN rect: not drawn: it asks for a language, a feature or an extension that isn't there [5]",
        "SVG_UNSUPPORTED foreignObject: an element; its switch draws another branch [3]",
        "SVG_UNSUPPORTED g: an element; its switch draws another branch [3]",
        "SVG_UNSUPPORTED wibble: 1 [3]",
    ];
    assert_eq!(reports(&i), expected);
}

fn embedded(svg: &str) -> String {
    let code: String = svg.bytes().map(|b| format!("%{b:02x}")).collect();
    format!("data:image/svg+xml,{code}")
}

#[test]
fn an_embedded_picture_is_cut_and_isolated_and_accounted_for() {
    let inner = r##"<svg xmlns="http://www.w3.org/2000/svg" width="10" height="10"><rect width="30" height="5" style="mix-blend-mode:multiply" wibble="1"/><blink/></svg>"##;
    let tidy = r##"<svg xmlns="http://www.w3.org/2000/svg" width="10" height="10"><rect width="10" height="5"/></svg>"##;
    let i = read(&format!(
        "\n<image id='over' width='20' height='20' href='{}'/><image id='tidy' width='20' height='20' href='{}'/>",
        embedded(inner),
        embedded(tidy)
    ));
    let doc = &i.document;
    let over = node(doc, "over");
    let group = doc.descendants(over).into_iter().find(|&n| doc.nodes[n].clip.is_some()).unwrap();
    assert!(doc.nodes[group].isolate);
    let clip = doc.clip_region(&doc.clips(&doc.nodes[group].clip.unwrap(), group)).unwrap().unwrap();
    assert_eq!(clip.path.bounding_box(), Rect::new(0.0, 0.0, 10.0, 10.0));
    let tidy = node(doc, "tidy");
    assert!(doc.descendants(tidy).iter().all(|&n| doc.nodes[n].clip.is_none() && !doc.nodes[n].isolate));
    let expected = [
        "SVG_UNSUPPORTED blink: an element, in an embedded picture [3]",
        "SVG_UNSUPPORTED wibble: 1, in an embedded picture [3]",
    ];
    assert_eq!(reports(&i), expected);
}

/// A swatch is a gradient of one stop, and a level line has no height to stretch a box over.
#[test]
fn a_gradient_of_one_color_paints_a_line() {
    let doc = read(
        r##"<linearGradient id="g"><stop stop-color="#123456" stop-opacity="0.5"/></linearGradient>
<path id="line" d="M0 5H50" stroke="url(#g)" stroke-opacity="0.5"/>"##,
    )
    .document;
    let Kind::Path(p) = &doc.nodes[node(&doc, "line")].kind else { panic!() };
    let Paint::Server(u) = p.stroke.as_ref().unwrap().paint else { panic!() };
    assert_eq!(doc.solid(u.node).unwrap().opacity, 0.5);
    let svg = doc.to_svg();
    assert!(svg.contains(r##"stroke="#123456" stroke-opacity="0.25""##), "{svg}");
}

/// A share of the viewport is another length in another viewport; nothing else splits a definition.
#[test]
fn a_definition_splits_only_where_its_lengths_differ() {
    let doc = read(
        r##"<mask id="share"><rect width="100%" height="100%" fill="#fff"/></mask>
<mask id="same"><rect width="50" height="50" fill="#fff"/></mask>
<svg width="10" height="10"><rect id="a" width="9" height="9" mask="url(#share)"/><rect id="b" width="9" height="9" mask="url(#same)"/></svg>
<rect id="c" width="90" height="90" mask="url(#share)"/><rect id="d" width="90" height="90" mask="url(#same)"/>"##,
    )
    .document;
    let mask = |id: &str| doc.nodes[node(&doc, id)].mask.unwrap().node;
    assert_eq!(mask("b"), mask("d"));
    let extent = |id: &str| doc.bounds(mask(id)).unwrap().width();
    assert_eq!((extent("a"), extent("c")), (10.0, 100.0));
}

/// The first user has no height, which decides nothing for the second.
#[test]
fn a_mask_in_a_mask_is_kept_whoever_comes_first() {
    let doc = read(
        r##"<mask id="inner"><rect width="50" height="50" fill="#fff"/></mask>
<mask id="outer" maskUnits="userSpaceOnUse" width="100" height="100" mask="url(#inner)"><rect width="80" height="80" fill="#fff"/></mask>
<path d="M0 5H50" id="line" stroke="red" mask="url(#outer)"/><rect id="r" width="60" height="60" mask="url(#outer)"/>"##,
    )
    .document;
    let masks = |id: &str| doc.masks(&doc.nodes[node(&doc, id)].mask.unwrap(), node(&doc, id));
    assert_eq!(masks("r").unwrap().len(), 2);
    assert!(masks("line").is_none());
}

#[test]
fn what_is_no_svg_is_an_error() {
    let fonts = Fonts::new([]);
    for text in [
        "",
        "hello",
        "<svg",
        "<html/>",
        "<svg xmlns='http://www.w3.org/2000/svg' width='0' height='3'/>",
        "\u{1f}\u{8b}",
    ] {
        assert!(import(text.as_bytes(), &fonts).is_err(), "{text:?}");
    }
    assert!(import(&[0x1f, 0x8b, 8, 0, 0], &fonts).is_err());
    assert!(import(&[0xff, 0xfe, 0x3c], &fonts).is_err());
}

#[test]
fn a_file_of_deep_or_doubling_references_is_bounded() {
    let fonts = Fonts::new([]);
    let start = std::time::Instant::now();
    let read = |body: String| import(format!("{HEAD}{body}</svg>").as_bytes(), &fonts);
    // Each level uses the one below it twice.
    let mut body = String::from(r##"<g id="g0"><path d="M0 0H1V1Z"/></g>"##);
    for i in 1..60 {
        body += &format!(r##"<g id="g{i}"><use xlink:href="#g{0}"/><use xlink:href="#g{0}"/></g>"##, i - 1);
    }
    assert!(read(body).is_err());
    // Definitions that each use the next one twice.
    for (tag, name) in [("pattern", "fill"), ("mask", "mask"), ("clipPath", "clip-path"), ("marker", "marker-start")] {
        let shape = |i: usize| format!(r##"<path d="M0 0H1V1Z" {name}="url(#p{i})"/>"##);
        let body: String = (0..60)
            .map(|i| format!(r#"<{tag} id="p{i}" width="1" height="1">{0}{0}</{tag}>"#, shape(i + 1)))
            .collect();
        if let Ok(i) = read(body + &shape(0)) {
            let l = i.document.lower();
            assert!(l.refused.len() < 100, "{tag}: {}", l.refused.len());
        }
    }
    // A pattern is lowered for each of its uses.
    let shape = |i: usize| format!(r##"<path d="M0 0H1V1Z" fill="url(#p{i})"/>"##);
    let tile = |i: usize| format!(r#"<pattern id="p{i}" patternUnits="userSpaceOnUse" width="1" height="1">{0}{0}</pattern>"#, shape(i + 1));
    let l = read((0..40).map(tile).collect::<String>() + &shape(0)).unwrap().document.lower();
    assert!(l.refused.len() < 100, "{}", l.refused.len());
    let _ = read("<g>".repeat(100_000) + &"</g>".repeat(100_000));
    // A mask that uses itself.
    let cycle = r##"<mask id="m"><rect width="1" height="1" mask="url(#m)"/></mask><rect width="9" height="9" mask="url(#m)"/>"##;
    let i = read(cycle.into()).unwrap();
    assert!(i.reports.iter().any(|r| r.code == "SVG_NOT_DRAWN"), "{:?}", i.reports);
    assert!(start.elapsed().as_secs() < 60, "{:?}", start.elapsed());
}

/// An import is baked into packages, so every host must give the same bits: these come from sines and cube roots.
#[test]
fn the_bits_are_the_same_everywhere() {
    let mut body = String::new();
    for i in 0..400 {
        let (a, b, c) = (i * 7 % 60, i * 13 % 90 + 1, i * 29 % 360);
        body += &format!(
            r#"<path d="M{a} {b}A{b} {a}.5 {c} {} {} {b} {c}a{a} {b} 30 1 0 -{b} 5" transform="rotate({c}) skewX({a})"/>"#,
            i % 2,
            i / 2 % 2
        );
        body += &format!(r#"<ellipse rx="{b}" ry="{a}.1"/><rect width="99" height="{b}" rx="{a}.3"/>"#);
    }
    let hash = read(&body).document.to_svg().bytes().fold(0xcbf29ce484222325_u64, |h, b| {
        (h ^ u64::from(b)).wrapping_mul(0x100000001b3)
    });
    assert_eq!(hash, 0x665106bf909b987a, "{hash:#x}");
}

/// The document written back as SVG says the same as the file: importing that gives the same outlines, in
/// the same places, with the same paints.
#[test]
fn written_back_it_reads_the_same() {
    let files = [
        GRADIENTS.to_string(),
        r##"<symbol id="s" viewBox="0 0 10 10"><circle cx="5" cy="5" r="5" fill="none" stroke="red" stroke-dasharray="1 2"/></symbol>
<use xlink:href="#s" width="50" height="50"/><rect transform="rotate(30)" width="9" height="4" style="paint-order:stroke" stroke="blue"/>"##
            .to_string(),
    ];
    for body in files {
        let doc = read(&body).document;
        let again = import(doc.to_svg().as_bytes(), &Fonts::new([])).unwrap().document;
        assert_eq!(drawn(&doc), drawn(&again));
    }
}

fn drawn(doc: &Document) -> Vec<String> {
    let mut out = Vec::new();
    let mut stack = vec![(doc.root, Affine::IDENTITY)];
    while let Some((id, place)) = stack.pop() {
        let node = &doc.nodes[id];
        let place = place * node.place;
        if let Kind::Path(p) = &node.kind {
            let paint = p.fill.as_ref().map(|f| match &f.paint {
                Paint::Color(c) => format!("{c:?} {}", f.opacity),
                Paint::Server(u) => match doc.solid(u.node) {
                    Some(s) => format!("{:?} {}", s.color, s.opacity * f.opacity),
                    None => format!("{:?} {:?} {}", doc.gradient_map(u, id), doc.ramp(u.node), f.opacity),
                },
            });
            out.push(format!("{} {place:?} {paint:?} {:?}", p.outline.to_svg(), p.stroke));
        }
        stack.extend(node.children.iter().rev().map(|&c| (c, place)));
    }
    out
}
