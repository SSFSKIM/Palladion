//! What a document is in the renderer's terms: names and places stay, equal effects become equal items however a
//! program wrote them, and what can't be said is refused by name.
use kurbo::{Affine, Shape as _};
use palladion_vector::svg::lower::{Draw, Ground, Group, Ink, Item, Lowered, Pixels, Soft};
use palladion_vector::shape::FillRule;
use palladion_vector::svg::{Color, Document, Fonts, import};

fn read(body: &str) -> (Document, Lowered) {
    let text = format!(r#"<svg xmlns="http://www.w3.org/2000/svg" width="100" height="100">{body}</svg>"#);
    let doc = import(text.as_bytes(), &Fonts::new([])).unwrap().document;
    let lowered = doc.lower();
    (doc, lowered)
}

/// The item of the element of that id, wherever it is.
fn item<'a>(doc: &Document, items: &'a [Item], id: &str) -> Option<&'a Item> {
    let node = doc.find(id).unwrap();
    items.iter().find_map(|i| match i {
        Item::Draw(d) => (d.node == node).then_some(i),
        Item::Group(g) if g.node == node => Some(i),
        Item::Group(g) => item(doc, &g.items, id),
    })
}

fn group<'a>(doc: &Document, l: &'a Lowered, id: &str) -> &'a Group {
    match item(doc, &l.items, id) {
        Some(Item::Group(g)) => g,
        i => panic!("{id} is {i:?}"),
    }
}

fn draw<'a>(doc: &Document, l: &'a Lowered, id: &str) -> &'a Draw {
    match item(doc, &l.items, id) {
        Some(Item::Draw(d)) => d,
        i => panic!("{id} is {i:?}"),
    }
}

/// Every draw of a filtered group, in order, through groups that only hold them.
fn draws<'a>(items: &'a [Item]) -> Vec<&'a Draw> {
    let one = |i: &'a Item| match i {
        Item::Draw(d) => vec![d],
        Item::Group(g) => draws(&g.items),
    };
    items.iter().flat_map(one).collect()
}

fn soft(d: &Draw) -> &Soft {
    match &d.paint {
        Ground::Soft(s) => s,
        p => panic!("{p:?}"),
    }
}

#[test]
fn an_element_is_found_and_moved_by_its_id() {
    let (doc, l) = read(
        r#"<g id="arm" transform="translate(5 6)"><rect id="hand" transform="scale(2)" width="4" height="4" opacity="0.5"/>
        <path id="line" d="M0,0H9" stroke="red" fill="blue"/></g>"#,
    );
    assert_eq!(group(&doc, &l, "arm").place, Affine::translate((5.0, 6.0)));
    let hand = draw(&doc, &l, "hand");
    assert_eq!((hand.place, hand.opacity), (Affine::scale(2.0), 0.5));
    // A fill and a stroke are two draws of one element.
    assert!(matches!(group(&doc, &l, "line").items[..], [Item::Draw(_), Item::Draw(Draw { ink: Ink::Stroke { .. }, .. })]));
}

#[test]
fn a_shadow_is_its_picture_moved_whoever_wrote_it() {
    let shape = r#"<rect x="20" y="20" width="10" height="10" fill="red"/>"#;
    let short = r#"<feDropShadow dx="3" dy="4" stdDeviation="2" flood-color="lime" flood-opacity="0.5"/>"#;
    let long = r#"<feOffset in="SourceAlpha" dx="3" dy="4"/><feGaussianBlur stdDeviation="2" result="b"/>
        <feFlood flood-color="lime" flood-opacity="0.5"/><feComposite in2="b" operator="in"/>
        <feMerge><feMergeNode/><feMergeNode in="SourceGraphic"/></feMerge>"#;
    for filter in [short, long] {
        let (doc, l) = read(&format!(
            r##"<filter id="f" x="-2" y="-2" width="5" height="5" color-interpolation-filters="sRGB">{filter}</filter>
            <g id="g" filter="url(#f)">{shape}</g>"##
        ));
        let all = draws(&group(&doc, &l, "g").items);
        let [shadow, graphic] = all[..] else { panic!("{} draws", all.len()) };
        assert_eq!(graphic.paint, Ground::Color(Color { r: 255, g: 0, b: 0 }));
        assert_eq!((shadow.place, shadow.opacity), (Affine::translate((3.0, 4.0)), 0.5));
        let s = soft(shadow);
        assert_eq!((s.sigma, s.tint, s.inverse), ([2.0; 2], Some(Color { r: 0, g: 255, b: 0 }), false));
        // The picture is the shape where it is, so shadows that lie elsewhere share it.
        assert_eq!(draws(&s.content)[0].outline.bounding_box(), graphic.outline.bounding_box());
        assert!(l.refused.is_empty() && l.altered.is_empty());
    }
}

/// As Figma writes it.
const INNER: &str = r#"<filter id="f" filterUnits="userSpaceOnUse" x="0" y="0" width="60" height="60" color-interpolation-filters="sRGB">
<feFlood flood-opacity="0" result="none"/><feBlend in="SourceGraphic" in2="none" result="shape"/>
<feColorMatrix in="SourceAlpha" values="0 0 0 0 0 0 0 0 0 0 0 0 0 0 0 0 0 0 127 0" result="hard"/>
<feOffset dy="2"/><feGaussianBlur stdDeviation="3"/><feComposite in2="hard" operator="arithmetic" k2="-1" k3="1"/>
<feColorMatrix values="0 0 0 0 1 0 0 0 0 0 0 0 0 0 0 0 0 0 0.25 0"/><feBlend in2="shape"/></filter>"#;

#[test]
fn an_inner_shadow_is_the_shape_again_and_needs_no_mask() {
    let one = r##"<g id="g" filter="url(#f)"><rect x="10" y="10" width="20" height="20" opacity="0.5"/></g>"##;
    let two = r##"<g id="g" filter="url(#f)"><rect x="10" y="10" width="20" height="20"/><circle cx="30" cy="30" r="9"/></g>"##;
    for (shapes, body) in [(1, one), (2, two)] {
        let (doc, l) = read(&format!("{INNER}{body}"));
        let items = &group(&doc, &l, "g").items;
        let all = draws(items);
        assert_eq!(all.len(), shapes + 1);
        let shadow = all[shapes];
        let s = soft(shadow);
        assert_eq!((s.sigma, s.tint, s.inverse), ([3.0; 2], Some(Color { r: 255, g: 0, b: 0 }), true));
        assert_eq!((shadow.place, shadow.opacity), (Affine::translate((0.0, 2.0)), 0.25));
        // Of two shapes, their union.
        let corner = if shapes == 1 { 30.0 } else { 39.0 };
        let b = (shadow.place * shadow.outline.clone()).bounding_box();
        assert!((b.x0 - 10.0).abs() < 1e-6 && (b.x1 - corner).abs() < 1e-6 && (b.y1 - corner).abs() < 1e-6, "{b}");
        assert!(!items.iter().any(|i| matches!(i, Item::Group(Group { mask: Some(_), .. }))));
    }
}

/// As other programs write it: the alpha turned round, blurred, moved, coloured and kept inside the shape.
#[test]
fn an_inner_shadow_by_an_alpha_turned_round_is_the_same() {
    let turns = [
        r#"<feComponentTransfer in="SourceAlpha"><feFuncA type="table" tableValues="1 0"/></feComponentTransfer>"#,
        r#"<feComponentTransfer in="SourceAlpha"><feFuncA type="linear" slope="-1" intercept="1"/></feComponentTransfer>"#,
        r#"<feColorMatrix in="SourceAlpha" values="0 0 0 0 0 0 0 0 0 0 0 0 0 0 0 0 0 0 -1 1"/>"#,
    ];
    let one = r#"<rect x="10" y="10" width="20" height="20" opacity="0.5"/>"#;
    let two = r#"<rect x="10" y="10" width="20" height="20"/><circle cx="30" cy="30" r="9"/>"#;
    for turn in turns {
        for (shapes, body) in [(1, one), (2, two)] {
            for (region, inverse) in [(r#"x="-20" y="-20" width="90" height="90""#, true), (r#"x="5" y="5" width="90" height="90""#, false)] {
                let (doc, l) = read(&format!(
                    r##"<filter id="f" filterUnits="userSpaceOnUse" {region} color-interpolation-filters="sRGB">{turn}
                    <feGaussianBlur stdDeviation="3"/><feOffset dy="2" result="b"/><feFlood flood-color="red" flood-opacity="0.5"/>
                    <feComposite in2="b" operator="in"/><feComposite in2="SourceAlpha" operator="in" result="s"/>
                    <feMerge><feMergeNode in="SourceGraphic"/><feMergeNode in="s"/></feMerge></filter>
                    <g id="g" filter="url(#f)">{body}</g>"##
                ));
                assert!(l.refused.is_empty() && l.altered.is_empty(), "{:?}", l.refused);
                let all = draws(&group(&doc, &l, "g").items);
                assert_eq!(all.len(), shapes + 1);
                let (shadow, s) = (all[shapes], soft(all[shapes]));
                // Beside the region's edge the blur reads nothing where the turned alpha ends.
                assert_eq!((s.sigma, s.tint, s.inverse), ([3.0; 2], Some(Color { r: 255, g: 0, b: 0 }), inverse));
                assert_eq!((shadow.place, shadow.opacity), (Affine::translate((0.0, 2.0)), 0.5 / (3 - shapes) as f64));
                assert_eq!(draws(&s.content).len(), if inverse { shapes } else { 1 });
                let b = (shadow.place * shadow.outline.clone()).bounding_box();
                assert!((b.y0 - 10.0).abs() < 1e-6 && (b.x1 - if shapes == 1 { 30.0 } else { 39.0 }).abs() < 1e-6, "{b}");
            }
        }
    }
}

#[test]
fn a_function_of_each_channel_goes_into_the_colours() {
    let of = |f: &str| {
        let (doc, l) = read(&format!(
            r##"<filter id="f" color-interpolation-filters="sRGB"><feComponentTransfer>{f}</feComponentTransfer></filter>
            <g id="g" filter="url(#f)"><rect width="9" height="9" fill="#336600" opacity="0.5"/></g>"##
        ));
        let Some(Item::Group(g)) = item(&doc, &l.items, "g") else { return None };
        draws(&g.items).first().map(|d| (d.paint.clone(), d.opacity))
    };
    let color = |r, g, b| Ground::Color(Color { r, g, b });
    for (f, want) in [
        (r#"<feFuncR type="table" tableValues="1 0"/><feFuncB type="linear" intercept="0.2"/>"#, Some((Some(color(204, 102, 51)), 0.5))),
        (r#"<feFuncG type="discrete" tableValues="0 1"/><feFuncR type="gamma" exponent="2"/>"#, Some((Some(color(10, 0, 0)), 0.5))),
        (r#"<feFuncR type="table" tableValues="0 0 0.5 1 1 1"/>"#, Some((Some(color(0, 102, 0)), 0.5))),
        (r#"<feFuncA type="table" tableValues="0 0.5"/>"#, Some((Some(color(51, 102, 0)), 0.25))),
        // A curve of an alpha that isn't full, and black where nothing was beside a colour.
        (r#"<feFuncA type="gamma" exponent="2"/>"#, None),
        (r#"<feFuncA type="table" tableValues="1 0"/>"#, None),
        // Where nothing was is what they make of black.
        (r#"<feFuncR type="linear" slope="0" intercept="1"/><feFuncG type="linear" slope="0"/><feFuncB type="linear" slope="0"/>
            <feFuncA type="table" tableValues="1 0"/>"#, Some((None, 1.0))),
    ] {
        let want = want.map(|(paint, opacity)| (paint.unwrap_or(color(255, 0, 0)), opacity));
        let got = of(f).map(|(paint, opacity)| match paint {
            Ground::Soft(s) => (Ground::Color(s.tint.unwrap()), opacity),
            paint => (paint, opacity),
        });
        assert_eq!(got, want, "{f}");
    }
    // Colours that mix and a function that is no line: near, and said so.
    let (_, l) = read(
        r##"<filter id="f" color-interpolation-filters="sRGB"><feComponentTransfer><feFuncR type="gamma" exponent="3"/></feComponentTransfer></filter>
        <g filter="url(#f)"><rect width="9" height="9" fill="#336600"/><rect width="4" height="9" fill="#ffffff" opacity="0.5"/></g>"##,
    );
    assert_eq!(l.altered.len(), 1);
}

#[test]
fn blurs_in_a_row_are_one_and_the_filters_region_cuts() {
    let (doc, l) = read(
        r##"<filter id="f" filterUnits="userSpaceOnUse" x="0" y="0" width="50" height="30">
        <feGaussianBlur stdDeviation="3"/><feGaussianBlur stdDeviation="4"/></filter>
        <rect id="far" x="22" y="12" width="2" height="2" filter="url(#f)"/>
        <rect id="cut" x="40" y="10" width="20" height="10" filter="url(#f)"/>"##,
    );
    let far = draws(&group(&doc, &l, "far").items);
    assert_eq!((far.len(), soft(far[0]).sigma), (1, [5.0; 2]));
    // The part of the graphic outside the region is not blurred, nor is anything shown there.
    let cut = draws(&group(&doc, &l, "cut").items)[0];
    assert_eq!(cut.outline.bounding_box().x1, 50.0);
    let mut inner = soft(cut);
    while let Item::Draw(d) = &inner.content[0] {
        inner = soft(d);
    }
    let Item::Group(Group { clip: Some(clip), .. }) = &inner.content[0] else { panic!("{:?}", inner.content) };
    assert_eq!(clip.path.bounding_box().x1, 50.0);
}

#[test]
fn a_colour_matrix_goes_into_the_colours() {
    let (doc, l) = read(
        r##"<filter id="f" color-interpolation-filters="sRGB"><feColorMatrix type="saturate" values="0"/></filter>
        <g id="g" filter="url(#f)"><rect width="9" height="9" fill="#ff0000"/><rect width="4" height="4" fill="#ffffff"/></g>"##,
    );
    let gray = |v| Ground::Color(Color { r: v, g: v, b: v });
    let paints: Vec<_> = draws(&group(&doc, &l, "g").items).iter().map(|d| d.paint.clone()).collect();
    assert_eq!(paints, [gray(54), gray(255)]);
}

const RED_DOT: &str = "iVBORw0KGgoAAAANSUhEUgAAAAEAAAABCAYAAAAfFcSJAAAADUlEQVR4nGP4z8DwHwAFAAH/iZk9HQAAAABJRU5ErkJggg==";

/// The colour and alpha a picture of one pixel holds.
fn pixel(p: &Pixels) -> Vec<u8> {
    let mut decoder = png::Decoder::new(std::io::Cursor::new(&p.data[..]));
    decoder.set_transformations(png::Transformations::normalize_to_color8());
    let mut reader = decoder.read_info().unwrap();
    let mut pixels = vec![0; reader.output_buffer_size().unwrap()];
    let size = reader.next_frame(&mut pixels).unwrap().buffer_size();
    pixels.truncate(size);
    pixels
}

/// Illustrator's opacity mask: a picture turned to its negative, in a mask.
#[test]
fn a_colour_matrix_goes_into_an_image_in_a_mask() {
    let negative = r#"<feColorMatrix color-interpolation-filters="sRGB" values="-1 0 0 0 1 0 -1 0 0 1 0 0 -1 0 1 0 0 0 1 0"/>"#;
    let (doc, l) = read(&format!(
        r##"<filter id="f">{negative}</filter>
        <mask id="m"><g filter="url(#f)"><image width="50" height="50" href="data:image/png;base64,{RED_DOT}"/>
        <rect x="60" width="9" height="9" fill="#336699"/></g></mask>
        <g id="g" mask="url(#m)"><rect width="99" height="99"/></g>"##
    ));
    assert!(l.refused.is_empty() && l.altered.is_empty(), "{:?} {:?}", l.refused, l.altered);
    let mask = group(&doc, &l, "g").mask.as_ref().unwrap();
    let [image, shape] = draws(&mask.items)[..] else { panic!("{mask:?}") };
    assert_eq!(pixel(pixels(image)), [0, 255, 255]);
    assert_eq!(shape.paint, Ground::Color(Color { r: 204, g: 153, b: 102 }));
}

#[test]
fn a_colour_matrix_that_makes_an_alpha_goes_where_nothing_mixes() {
    let of = |matrix: &str, body: &str| {
        let f = format!(r#"<filter id="f" x="0" y="0" width="1" height="1" color-interpolation-filters="sRGB"><feColorMatrix {matrix}/></filter>"#);
        let (doc, l) = read(&format!(r#"{f}<g id="g" filter="url(#f)">{body}</g>"#));
        let refused = l.refused.iter().map(|r| r.what.clone()).collect::<Vec<_>>();
        (item(&doc, &l.items, "g").cloned(), refused)
    };
    let all = |item: Option<Item>| {
        let Some(Item::Group(g)) = item else { panic!("{item:?}") };
        draws(&g.items).into_iter().cloned().collect::<Vec<_>>()
    };
    let color = |r, g, b| Ground::Color(Color { r, g, b });
    let light = r#"type="luminanceToAlpha""#;
    // Apart: each has its own, and what is half clear its colour's.
    let (made, refused) = of(light, r##"<rect width="9" height="9" fill="#fff" opacity=".5"/><rect x="20" width="9" height="9" fill="#0f0"/>"##);
    let made = all(made);
    assert!(refused.is_empty() && made.len() == 2);
    assert!((made[0].opacity - 1.0).abs() < 1e-3 && (made[1].opacity - 0.7154).abs() < 1e-3, "{made:?}");
    assert_eq!((&made[0].paint, &made[1].paint), (&color(0, 0, 0), &color(0, 0, 0)));
    // One over another, all opaque: the top one's, by a mask of greys.
    let (made, refused) = of(light, r##"<rect width="9" height="9" fill="#fff"/><rect width="5" height="9" fill="#0f0"/>"##);
    let Some(Item::Group(g)) = &made else { panic!("{made:?} {refused:?}") };
    let [Item::Group(g)] = &g.items[..] else { panic!("{g:?}") };
    let mask = g.mask.as_ref().unwrap();
    let greys: Vec<_> = draws(&mask.items).iter().map(|d| d.paint.clone()).collect();
    assert_eq!((greys, mask.alpha), (vec![color(255, 255, 255), color(182, 182, 182)], false));
    assert_eq!(draws(&g.items).iter().map(|d| d.paint.clone()).collect::<Vec<_>>(), [color(0, 0, 0)]);
    // One over another, half clear: a pixel's lightness is no layer's.
    let (made, refused) = of(light, r##"<rect width="9" height="9" fill="#fff" opacity=".5"/><rect width="5" height="9" fill="#0f0"/>"##);
    assert!(made.is_none() && refused == ["feColorMatrix"]);
    // A colour that takes from the alpha, and one that is there where nothing was.
    let (made, _) = of(r#"values="1 0 0 1 0 0 1 0 0 0 0 0 1 0 0 0 0 0 1 0""#, r##"<rect width="9" height="9" fill="#003300" opacity=".5"/>"##);
    assert_eq!((all(made.clone())[0].paint.clone(), all(made)[0].opacity), (color(128, 51, 0), 0.5));
    let (made, _) = of(r#"values="1 0 0 0 0 0 1 0 0 0 0 0 1 0 1 0 0 0 0 1""#, r##"<rect width="9" height="9" fill="#f00"/>"##);
    assert_eq!(all(made).iter().map(|d| d.paint.clone()).collect::<Vec<_>>(), [color(0, 0, 255), color(255, 0, 255)]);
    // An image has its pixels' own.
    let (made, _) = of(light, &format!(r#"<image width="9" height="9" opacity=".5" href="data:image/png;base64,{RED_DOT}"/>"#));
    assert_eq!((pixel(pixels(&all(made.clone())[0])), all(made)[0].opacity), (vec![0, 0, 0, 54], 1.0));
}

/// An alpha that comes of the colours reads them, in the picture before it too.
#[test]
fn an_alpha_made_of_a_colour_has_that_colour_drawn() {
    let red = r#"<feColorMatrix values="0 0 0 0 0 0 0 0 0 0 0 0 0 0 0 1 0 0 0 0"/>"#;
    let of = |before: &str| {
        let (doc, l) = read(&format!(
            r#"<filter id="f" x="0" y="0" width="1" height="1" color-interpolation-filters="sRGB">{before}{red}</filter>
            <g id="g" filter="url(#f)"><rect width="9" height="9"/></g>"#
        ));
        assert!(l.refused.is_empty(), "{:?}", l.refused);
        draws(&group(&doc, &l, "g").items).into_iter().cloned().collect::<Vec<_>>()
    };
    let [shape] = &of(r#"<feComponentTransfer><feFuncR type="linear" slope="0" intercept="1"/></feComponentTransfer>"#)[..] else { panic!() };
    assert_eq!((&shape.paint, shape.opacity), (&Ground::Color(Color { r: 0, g: 0, b: 0 }), 1.0));
    let [noise] = &of(r#"<feTurbulence type="fractalNoise" baseFrequency="0.2"/>"#)[..] else { panic!() };
    let alphas: std::collections::BTreeSet<u8> = pixel(pixels(noise)).chunks(4).map(|p| p[3]).collect();
    assert!(alphas.len() > 9, "{alphas:?}");
}

/// Where a ramp has run out to nothing, a filter finds nothing, whatever colour its last stop names.
#[test]
fn a_clear_end_of_a_ramp_stays_clear_under_a_colour_matrix() {
    let of = |ends: &str, stops: &[(f64, &str, f64)], opacity: f64| {
        let stops: String = stops.iter().map(|(at, c, o)| format!(r#"<stop offset="{at}" stop-color="{c}" stop-opacity="{o}"/>"#)).collect();
        let (doc, l) = read(&format!(
            r##"<radialGradient id="r" gradientUnits="userSpaceOnUse" cx="50" cy="50" r="20" {ends}>{stops}</radialGradient>
            <filter id="f" x="0" y="0" width="1" height="1"><feColorMatrix type="luminanceToAlpha"/></filter>
            <g id="g" filter="url(#f)"><g opacity="{opacity}"><rect width="99" height="99" fill="url(#r)"/></g></g>"##
        ));
        assert!(l.refused.is_empty(), "{:?}", l.refused);
        let all: Vec<_> = item(&doc, &l.items, "g").into_iter().flat_map(|g| draws(std::slice::from_ref(g))).collect();
        all.first().map(|d| match &d.paint {
            Ground::Gradient(g) => g.stops.iter().map(|s| (s.offset, (s.opacity * 100.0).round() / 100.0)).collect::<Vec<_>>(),
            p => panic!("{p:?}"),
        })
    };
    let ends = |stops: Option<Vec<(f64, f64)>>| {
        let stops = stops.unwrap();
        (stops[0], stops[stops.len() - 2], stops[stops.len() - 1])
    };
    let fade = [(0.0, "#fff", 1.0), (1.0, "#fff", 0.0)];
    // White to its very edge, and clear round it.
    assert_eq!(ends(of("", &fade, 1.0)), ((0.0, 1.0), (1.0, 1.0), (1.0, 0.0)));
    // In rings nothing lies beyond the edge.
    assert_eq!(ends(of(r#"spreadMethod="reflect""#, &fade, 1.0)).2, (1.0, 1.0));
    // Clear before it begins and between two clear stops, one of another colour.
    let hole = [(0.2, "#fff", 0.0), (0.4, "#fff", 1.0), (0.6, "#fff", 0.0), (0.8, "#0f0", 0.0), (1.0, "#fff", 1.0)];
    let at = |stops: &[(f64, f64)], from: f64, to: f64| stops.iter().filter(|s| (from..=to).contains(&s.0)).copied().collect::<Vec<_>>();
    let stops = of("", &hole, 1.0).unwrap();
    assert_eq!(at(&stops, 0.0, 0.2), [(0.2, 0.0), (0.2, 1.0)]);
    assert_eq!(at(&stops, 0.6, 0.8), [(0.6, 1.0), (0.6, 0.0), (0.8, 0.0), (0.8, 0.72)]);
    // Clear as a whole.
    assert_eq!(of("", &[(0.0, "#fff", 1.0), (1.0, "#000", 1.0)], 0.0), None);
}

#[test]
fn a_pattern_is_one_draw_for_each_of_its_shapes() {
    let (doc, l) = read(
        r##"<pattern id="p" x="1" width="5" height="5" patternUnits="userSpaceOnUse" patternTransform="rotate(30)">
        <rect width="5" height="5" fill="#ff0000"/><path d="M-1 -1L6 6" stroke="#00ff00"/></pattern>
        <pattern id="q" width=".25" height="1"><rect width="2" height="20" fill="url(#g)"/></pattern>
        <linearGradient id="g"><stop stop-color="#ff0000"/><stop offset="1"/></linearGradient>
        <circle id="a" cx="20" cy="20" r="10" fill="url(#p)" fill-opacity=".5"/>
        <rect id="b" width="16" height="16" fill="url(#q)"/>
        <path id="c" d="M0 9H20" fill="none" stroke="url(#p)" stroke-width="4"/>"##,
    );
    assert!(l.refused.is_empty() && l.altered.is_empty(), "{}", l.listing(&doc));
    let within = |id: &str| match &group(&doc, &l, id).items[..] {
        [Item::Group(g)] => g,
        i => panic!("{id} holds {i:?}"),
    };
    let a = within("a");
    assert!(a.opacity == 0.5 && a.clip.as_ref().is_some_and(|c| (c.path.area().abs() - 314.16).abs() < 0.1));
    let tiles = draws(&a.items);
    assert_eq!(tiles.len(), 2);
    // Tiles side by side are one area: nothing is left between them, and nothing lies twice.
    let ground = &tiles[0].outline;
    assert!(matches!(tiles[0].ink, Ink::Fill(FillRule::NonZero)));
    let at = (Affine::rotate(30f64.to_radians()).inverse() * kurbo::Point::new(20.0, 20.0)) + kurbo::Vec2::new(0.013, 0.017);
    for k in 0..40 {
        assert_eq!(ground.winding(at + kurbo::Vec2::new(k as f64 * 0.25 - 5.0, 0.3)).abs(), 1, "{k}");
    }
    assert!((ground.area().abs() / 25.0).fract() < 1e-6);
    // What is no plain colour is there for each tile.
    assert_eq!(draws(&within("b").items).len(), 4);
    assert!(within("c").clip.is_some());
}

#[test]
fn a_tile_is_a_picture_of_its_own() {
    let (doc, l) = read(
        r##"<clipPath id="k"><rect width="10" height="10"/></clipPath>
        <pattern id="p" width="10" height="10" patternUnits="userSpaceOnUse"><rect width="6" height="6" style="mix-blend-mode:multiply"/></pattern>
        <pattern id="q" width="10" height="10" patternUnits="userSpaceOnUse"><g transform="translate(-5 -5)" clip-path="url(#k)"><rect width="20" height="20"/></g></pattern>
        <rect id="a" width="30" height="30" fill="url(#p)"/><rect id="b" width="30" height="30" fill="url(#q)"/>"##,
    );
    let within = |id: &str| match &group(&doc, &l, id).items[..] {
        [Item::Group(g)] => g,
        i => panic!("{id} holds {i:?}"),
    };
    assert!(within("a").isolate && !within("b").isolate);
    // The clip shows a quarter of each tile, not the tile.
    let clips = |items: &[Item]| {
        fn first(items: &[Item]) -> Option<kurbo::Rect> {
            items.iter().find_map(|i| match i {
                Item::Group(g) => g.clip.as_ref().map(|c| g.place.transform_rect_bbox(c.path.bounding_box())).filter(|r| r.x0 < 0.0).or_else(|| first(&g.items)),
                _ => None,
            })
        }
        first(items)
    };
    assert!(clips(&within("b").items).is_some(), "{:?}", within("b").items);
}

/// Every blend mode of a style, and of a filter's feBlend, is the renderer's of that name.
#[test]
fn every_blend_mode_is_kept() {
    let modes = "normal multiply screen overlay darken lighten color-dodge color-burn hard-light soft-light difference exclusion \
                 hue saturation color luminosity";
    for name in modes.split_whitespace() {
        let (doc, l) = read(&format!(
            r##"<filter id="f" color-interpolation-filters="sRGB"><feFlood flood-color="#48c"/><feBlend mode="{name}" in="SourceGraphic"/></filter>
            <rect width="9" height="9" fill="#c84"/>
            <g id="a" style="mix-blend-mode:{name}"><rect width="5" height="9"/><rect y="3" width="9" height="3"/></g>
            <rect id="b" width="9" height="9" filter="url(#f)"/>"##
        ));
        assert!(l.refused.is_empty(), "{name}: {:?}", l.refused);
        let a = group(&doc, &l, "a").blend;
        assert_eq!(a.to_string(), name);
        fn within(items: &[Item], name: &str) -> bool {
            items.iter().any(|i| match i {
                Item::Group(g) => g.blend.to_string() == name || within(&g.items, name),
                Item::Draw(d) => d.blend.to_string() == name,
            })
        }
        assert!(within(&[item(&doc, &l.items, "b").unwrap().clone()], name), "{name}");
    }
    // A style's alone.
    let (doc, l) = read(r##"<g id="a" style="mix-blend-mode:plus-lighter"><rect width="5" height="9"/><rect y="3" width="9" height="3"/></g>"##);
    assert_eq!(group(&doc, &l, "a").blend.to_string(), "plus-lighter");
    assert!(l.refused.is_empty() && l.altered.is_empty(), "{:?}", l.altered);
}

#[test]
fn what_cannot_be_said_is_refused_with_its_element() {
    let (doc, l) = read(
        r##"<pattern id="p" width="1e-6" height="1e-6" patternUnits="userSpaceOnUse"><rect width="2" height="2"/></pattern>
        <filter id="n"><feTile/></filter>
        <filter id="unread"><feTile/><feOffset in="SourceGraphic" dx="1"/></filter>
        <rect id="a" width="9" height="9" fill="url(#p)"/><rect id="b" width="9" height="9" filter="url(#n)"/>
        <rect id="d" width="9" height="9" filter="url(#unread)"/>
        <rect id="e" width="9" height="9" shape-rendering="crispEdges"/>"##,
    );
    let refused: Vec<_> = l.refused.iter().map(|r| (r.what.as_str(), r.node)).collect();
    let at = |id: &str| doc.find(id).unwrap();
    assert_eq!(refused, [("a pattern of too many tiles", at("a")), ("feTile", at("b"))]);
    assert_eq!((l.altered.len(), l.altered[0].node), (1, at("e")));
    assert!(l.listing(&doc).contains("refused feTile: <rect> #b line"), "{}", l.listing(&doc));
    assert!(item(&doc, &l.items, "d").is_some() && item(&doc, &l.items, "a").is_none());
}

#[test]
fn a_stroke_that_no_width_can_say_is_an_outline() {
    let (doc, l) = read(
        r#"<path id="plain" d="M10,10H50" fill="none" stroke="red" stroke-width="4" transform="rotate(30) scale(2)"/>
        <path id="squeezed" d="M10,10H50" fill="none" stroke="red" stroke-width="4" transform="scale(1 0.5)"/>
        <path id="dashed" d="M10,10H50" fill="none" stroke="red" stroke-width="4" stroke-dasharray="5 5"/>"#,
    );
    let ink = |id| draw(&doc, &l, id).ink.clone();
    assert!(matches!(ink("plain"), Ink::Stroke { width: 4.0, .. }));
    assert!(matches!((ink("squeezed"), ink("dashed")), (Ink::Fill(_), Ink::Fill(_))));
    assert_eq!(draw(&doc, &l, "dashed").outline.bounding_box().height(), 4.0);
}

fn pixels(d: &Draw) -> &Pixels {
    match &d.paint {
        Ground::Pixels(p) => p,
        p => panic!("{p:?}"),
    }
}

#[test]
fn an_image_is_a_paint_and_its_shadow_its_alpha() {
    let png = RED_DOT;
    let (doc, l) = read(&format!(
        r##"<filter id="f" x="-1" y="-1" width="3" height="3" color-interpolation-filters="sRGB"><feDropShadow dx="3" dy="4" stdDeviation="2"/></filter>
        <image id="i" x="10" y="20" width="30" height="30" opacity="0.5" href="data:image/png;base64,{png}"/>
        <g id="g" filter="url(#f)"><image width="5" height="5" href="data:image/png;base64,{png}"/></g>"##
    ));
    assert!(l.refused.is_empty() && l.altered.is_empty(), "{:?} {:?}", l.refused, l.altered);
    let all = draws(&l.items);
    let p = pixels(all[0]);
    let over = all[0].place * p.place;
    assert_eq!((p.media_type, all[0].node, all[0].opacity), ("image/png", doc.find("i").unwrap(), 0.5));
    assert_eq!(over.transform_rect_bbox(p.frame()), kurbo::Rect::new(10.0, 20.0, 40.0, 50.0));
    let [shadow, graphic] = draws(&group(&doc, &l, "g").items)[..] else { panic!() };
    let alpha = pixels(draws(&soft(shadow).content)[0]);
    assert_eq!((soft(shadow).tint, alpha.tint), (Some(Color { r: 0, g: 0, b: 0 }), Some(Color { r: 0, g: 0, b: 0 })));
    assert_eq!((&alpha.data, pixels(graphic).tint), (&pixels(graphic).data, None));
}

#[test]
fn noise_is_a_picture_as_fine_as_it_needs() {
    let grain = |body: &str, frequency: f64, octaves: u32, more: &str| {
        read(&format!(
            r##"<filter id="f" filterUnits="userSpaceOnUse" x="10" y="10" width="40" height="20">
            <feTurbulence baseFrequency="{frequency}" numOctaves="{octaves}" result="n"/>{body}</filter>
            <g id="g" filter="url(#f)"><circle cx="20" cy="20" r="9" fill="red"/>{more}</g>"##
        ))
    };
    let masked = r#"<feComposite in="SourceGraphic" in2="n" operator="in"/>"#;
    // A red shape through it is the shape in a paint: the noise, in red.
    let (doc, l) = grain(masked, 0.02, 1, "");
    let [one] = draws(&group(&doc, &l, "g").items)[..] else { panic!("{l:?}") };
    assert_eq!((one.outline.bounding_box().width(), pixels(one).tint), (18.0, Some(Color { r: 255, g: 0, b: 0 })));
    let p = pixels(one);
    assert!(l.altered.is_empty());
    // Several shapes need the mask.
    let (doc, l) = grain(masked, 0.02, 1, r#"<circle cx="30" cy="20" r="9" fill="blue"/>"#);
    let Item::Group(Group { mask: Some(mask), items, .. }) = &group(&doc, &l, "g").items[0] else { panic!("{l:?}") };
    assert_eq!((items.len(), mask.alpha, &pixels(draws(&mask.items)[0]).data), (2, true, &p.data));
    // 64 pixels for each of the 0.8 and 0.4 cells it has, right over the region.
    assert_eq!(p.size, [52.0, 26.0]);
    let over = p.place.transform_rect_bbox(p.frame());
    assert!((over.x0 - 10.0).abs() < 1e-9 && (over.x1 - 50.0).abs() < 1e-9 && (over.y1 - 30.0).abs() < 1e-9, "{over}");
    // Its colour is kept only where it is read: byte 25 is the kind of the PNG's pixels.
    let (doc, colored) = grain("", 0.02, 1, "");
    assert_eq!((p.data[25], pixels(draws(&group(&doc, &colored, "g").items)[0]).data[25]), (4, 6));
    // Finer noise than a film's frame of the whole file shows gets that frame's pixels, and says so.
    let (_, fine) = grain(masked, 0.5, 9, "");
    assert_eq!(fine.altered.len(), 1);
    assert!(fine.altered[0].what.contains("38.4 times"), "{:?}", fine.altered);
}

/// Pairs of a filter and what it filters, whose items say something else than the file, or cost without bound, unless
/// the lowering takes care.
#[test]
fn what_only_looks_like_a_simple_layer_is_told_apart() {
    let filtered = |filter: &str, body: &str| {
        read(&format!(
            r##"<filter id="f" filterUnits="userSpaceOnUse" x="10" y="10" width="40" height="40">{filter}</filter>
            <mask id="m"><rect width="99" height="99" fill="#777"/></mask>
            <g id="g" filter="url(#f)">{body}</g>"##
        ))
    };
    let whats = |l: &Lowered| [&l.refused, &l.altered].map(|r| r.iter().map(|r| r.what.clone()).collect::<Vec<_>>());
    let red = r#"<circle cx="30" cy="30" r="20" fill="red"/>"#;

    // A blend in what is filtered meets the graphic alone, not what lies below or the filter's own shadow.
    let blends = r#"<circle cx="25" cy="30" r="9" fill="red"/><circle cx="35" cy="30" r="9" style="mix-blend-mode:multiply"/>"#;
    let (doc, l) = filtered(r#"<feOffset dx="1"/>"#, blends);
    fn alone(items: &[Item]) -> bool {
        items.iter().all(|i| matches!(i, Item::Group(g) if g.isolate || alone(&g.items)))
    }
    assert!(alone(&group(&doc, &l, "g").items), "{l:?}");

    // Made hard, a shape that a mask thins out isn't.
    let hard = r#"<feColorMatrix values="0 0 0 0 0 0 0 0 0 0 0 0 0 0 0 0 0 0 127 0"/>"#;
    assert!(whats(&filtered(hard, red).1)[1].is_empty());
    let thin = r##"<g mask="url(#m)"><circle cx="30" cy="30" r="20"/></g>"##;
    assert_eq!(whats(&filtered(hard, thin).1)[1], ["the hard outline of a soft picture"]);

    // Colours that a matrix cuts off at full strength mix otherwise when each is cut off alone.
    let strong = r#"<feColorMatrix type="saturate" values="2" color-interpolation-filters="sRGB"/>"#;
    let two = r##"<circle cx="25" cy="30" r="9" fill="#e84" opacity=".5"/><circle cx="30" cy="30" r="9" fill="#48e" opacity=".5"/>"##;
    assert!(whats(&filtered(strong, r##"<circle cx="25" cy="30" r="9" fill="#e84" opacity=".5"/>"##).1)[1].is_empty());
    assert_eq!(whats(&filtered(strong, two).1)[1].len(), 1);

    // A blurred shape in a paint is not that paint's rectangle, blurred.
    let grain = r#"<feTurbulence baseFrequency="0.1" result="n"/><feComposite in="SourceGraphic" in2="n" operator="in"/>"#;
    let (doc, l) = filtered(&format!(r#"{grain}<feGaussianBlur stdDeviation="2"/>"#), red);
    let blurred = draws(&group(&doc, &l, "g").items)[0];
    assert!(draws(&soft(blurred).content)[0].outline.elements().len() != 5, "{blurred:?}");

    // Subtracting colours is subtracting alphas only where both are of one colour.
    let minus = r#"<feGaussianBlur in="SourceAlpha" stdDeviation="2"/><feComposite in2="SourceGraphic" operator="arithmetic" k2="-1" k3="1"/>"#;
    assert_eq!(whats(&filtered(minus, red).1)[0], ["feComposite arithmetic"]);
    assert!(whats(&filtered(minus, r#"<circle cx="30" cy="30" r="20"/>"#).1)[0].is_empty());
    let colored = format!(r#"{minus}<feColorMatrix values="0 0 0 0 1 0 0 0 0 0 0 0 0 0 0 0 0 0 1 0"/>"#);
    assert!(whats(&filtered(&colored, red).1)[0].is_empty());

    // A sum adds alphas too, as its own blend mode does, and what counts for more than one is there again.
    let glow = |operator: &str| format!(r#"<feGaussianBlur stdDeviation="2" result="b"/><feComposite in="SourceGraphic" in2="b" {operator}/>"#);
    fn deepest(items: &[Item]) -> usize {
        items.iter().map(|i| if let Item::Group(g) = i { 1 + deepest(&g.items) } else { 1 }).max().unwrap_or(0)
    }
    // How strong each layer of the sum is, and how many groups lie in one another.
    let sums = |operator: &str| {
        let (doc, l) = filtered(&glow(operator), red);
        assert!(whats(&l)[0].is_empty(), "{operator}: {:?}", l.refused);
        let of = |i: &Item| match i {
            Item::Draw(d) if d.blend.to_string() == "plus-lighter" => d.opacity,
            Item::Group(g) if g.blend.to_string() == "plus-lighter" => g.opacity,
            i => panic!("{operator}: {i:?}"),
        };
        let mut items = &group(&doc, &l, "g").items[..];
        while let [Item::Group(g)] = items {
            items = &g.items;
        }
        (items.iter().map(of).collect::<Vec<_>>(), deepest(&l.items))
    };
    for same in [r#"operator="lighter""#, r#"operator="arithmetic" k2="1" k3="1""#] {
        assert_eq!(sums(same).0, [1.0, 1.0], "{same}");
    }
    assert_eq!(sums(r#"operator="arithmetic" k2="0.5" k3="1""#).0, [1.0, 0.5]);
    assert_eq!(sums(r#"operator="arithmetic" k2="2.5" k3="1""#), (vec![1.0, 1.0, 1.0, 0.5], sums(r#"operator="lighter""#).1));
    assert_eq!((sums(r#"operator="atop""#).0.len(), sums(r#"operator="xor""#).0.len()), (2, 2));
    // One sum after another is one sum.
    let more = r#"<feComposite in2="b" operator="arithmetic" k2="1" k3="3"/>"#.repeat(9);
    let (_, l) = filtered(&format!("{}{more}", glow(r#"operator="lighter""#)), red);
    assert!(whats(&l)[0].is_empty() && deepest(&l.items) < 8, "{}", deepest(&l.items));
    // Coloured, it keeps the alpha that it has: a picture of the sum, not layers that cover one another.
    let (_, l) = filtered(&format!(r#"{}<feColorMatrix values="0 0 0 0 1 0 0 0 0 0 0 0 0 0 0 0 0 0 1 0"/>"#, glow(r#"operator="lighter""#)), red);
    assert_eq!(draws(&soft(draws(&l.items)[0]).content).len(), 2);
    for other in [r#"k1="1""#, r#"k2="1" k3="1" k4="0.1""#] {
        assert_eq!(whats(&filtered(&glow(&format!(r#"operator="arithmetic" {other}"#)), red).1)[0], ["feComposite arithmetic"]);
    }

    // What is faint takes as much away as it shows, though a picture's inverse counts a paint as opaque.
    let faint = |opacity: &str| {
        let flood = format!(r#"<feFlood flood-opacity="{opacity}" x="10" y="10" width="20" height="40" result="b"/>"#);
        let (_, l) = filtered(&format!(r#"{flood}<feComposite in="b" in2="SourceGraphic" operator="out"/>"#), &format!(r#"<circle cx="30" cy="30" r="20" opacity="{opacity}"/>"#));
        fn inner(items: &[Item]) -> usize {
            let of = |d: &Draw| if let Ground::Soft(s) = &d.paint { 1 + inner(&s.content) } else { 0 };
            draws(items).into_iter().map(of).max().unwrap_or(0)
        }
        inner(&l.items)
    };
    assert_eq!((faint("1"), faint("0.5")), (0, 2));

    // Each line doubles what the one before made.
    let double = r#"<feMerge result="a"><feMergeNode in="a"/><feMergeNode in="a"/></feMerge>"#.repeat(60);
    let start = r#"<feOffset dx="1" result="a"/>"#;
    assert_eq!(whats(&filtered(&format!("{start}{double}"), red).1)[0], ["a filter of too many layers"]);
}

#[test]
fn sizes_out_of_all_proportion_cost_no_more_than_others() {
    let (doc, l) = read(
        r##"<filter id="n" filterUnits="userSpaceOnUse" x="0" y="0" width="1e8" height="0.0001">
        <feTurbulence baseFrequency="0.5" numOctaves="9"/></filter><rect width="9" height="9" filter="url(#n)"/>
        <path id="d" d="M0,50H400" fill="none" stroke="red" stroke-width="4" stroke-dasharray="0.000001 0.000003"/>
        <linearGradient id="p" x1="1" x2="1"><stop stop-color="red"/><stop offset="1" stop-color="blue"/></linearGradient>
        <rect id="r" width="9" height="9" fill="url(#p)"/>"##,
    );
    assert!(l.refused.is_empty(), "{:?}", l.refused);
    let line = draw(&doc, &l, "d");
    assert!(matches!(line.ink, Ink::Stroke { .. }) && (line.opacity - 0.25).abs() < 1e-9);
    // SVG gives a gradient without length its last colour.
    assert_eq!(draw(&doc, &l, "r").paint, Ground::Color(Color { r: 0, g: 0, b: 255 }));
}
