//! What an author's program gets of a file: that hidden parts are there and change nothing that is seen.
use palladion_vector::svg::parts::{Parts, Size, parts};
use palladion_vector::svg::{Fonts, import, import_parts};
use serde_json::Value;

const HEAD: &str = r#"<svg xmlns="http://www.w3.org/2000/svg" width="100" height="100">"#;

fn read(body: &str) -> (Parts, Value) {
    let made = parts(format!("{HEAD}{body}</svg>").as_bytes(), &Fonts::new([]), Size::Any).unwrap();
    let told = serde_json::from_str(&made.json).unwrap();
    (made, told)
}

fn nodes(told: &Value) -> &Vec<Value> {
    told["nodes"].as_array().unwrap()
}

fn id<'a>(told: &'a Value, node: &Value) -> Option<&'a str> {
    told["elements"][node["element"].as_u64()? as usize]["id"].as_str()
}

/// The ids of the nodes that hide themselves, and of all that aren't seen.
fn hidden(told: &Value) -> (Vec<&str>, Vec<&str>) {
    let (mut own, mut all, mut unseen) = (Vec::new(), Vec::new(), Vec::new());
    for n in nodes(told) {
        let hides = n["properties"]["Visible"] == serde_json::json!([0.0]);
        let above = n["parent"].as_i64().unwrap();
        unseen.push(hides || (above >= 0 && unseen[above as usize]));
        let Some(id) = id(told, n) else { continue };
        if hides {
            own.push(id);
        }
        if *unseen.last().unwrap() {
            all.push(id);
        }
    }
    (own, all)
}

#[test]
fn a_part_of_a_hidden_group_that_shows_itself_is_seen() {
    let (_, told) = read(
        r##"<g id="face" visibility="hidden"><rect id="a" width="9" height="9"/>
        <rect id="b" x="20" width="9" height="9" visibility="visible"/></g>"##,
    );
    assert_eq!(hidden(&told).1, ["a"]);
    let middle = |i: usize| told["drawing"][i].as_f64().unwrap() + told["drawing"][i + 2].as_f64().unwrap();
    assert_eq!((middle(0), middle(1)), (0.0, 0.0));
}

#[test]
fn a_hidden_use_holds_what_it_would_show() {
    let (_, told) = read(
        r##"<defs><g id="eye"><circle id="pupil" r="5"/></g></defs><rect id="body" width="50" height="50"/>
        <use id="left" href="#eye" x="20" y="20" display="none"/><use id="right" href="#eye" x="30" y="20"/>"##,
    );
    assert_eq!(hidden(&told).0, ["left"]);
    let pupils = nodes(&told).iter().filter(|n| id(&told, n) == Some("pupil"));
    assert_eq!(pupils.count(), 2);
}

/// What only a definition, a clip or a mask hides is nobody's part.
#[test]
fn hidden_parts_of_definitions_are_left_out() {
    let clip = |more: &str| {
        read(&format!(
            r##"<mask id="m"><rect width="50" height="50" fill="#fff"/>{more}</mask><clipPath id="c">
            <rect width="40" height="50"/>{more}</clipPath><pattern id="p" width="9" height="9"><path d="M0 0h1v1z"/>{more}
            </pattern><g mask="url(#m)"><rect id="a" width="60" height="60" clip-path="url(#c)" fill="url(#p)"/></g>"##
        ))
    };
    let (with, told) = clip(r##"<rect width="99" height="99" fill="#fff" display="none"/>"##);
    assert_eq!(hidden(&told).1, [""; 0]);
    assert_eq!((with.verbs, with.points), (clip("").0.verbs, clip("").0.points));
}

const SHOWN: &str = r##"<filter id="f"><feDropShadow dx="1" dy="1" stdDeviation="1"/></filter>
<linearGradient id="l"><stop stop-color="red"/><stop offset="1"/></linearGradient>
<g filter="url(#f)" opacity="0.5"><rect width="20" height="20" fill="url(#l)"/>{}</g>
<g style="isolation:isolate"><path d="M40 40h20v20z" style="mix-blend-mode:multiply"/>{}</g>{}"##;

/// The picture of a file is the same bytes whether or not its hidden parts are asked for.
#[test]
fn what_is_seen_does_not_depend_on_what_is_hidden() {
    let hides = r##"<g display="none"><rect width="90" height="90" filter="url(#f)"/><image href="data:,x"/></g>
        <path d="M0 0h70v70z" visibility="hidden" fill="url(#l)"/><circle r="80" opacity="0"/>"##;
    let file = format!("{HEAD}{}</svg>", SHOWN.replace("{}", hides));
    let fonts = Fonts::new([]);
    let seen = |i: palladion_vector::svg::Import| i.document.lower().to_document().to_svg();
    assert_eq!(seen(import(file.as_bytes(), &fonts).unwrap()), seen(import_parts(file.as_bytes(), &fonts).unwrap()));
    let (with, without) = (read(&SHOWN.replace("{}", hides)).1, read(&SHOWN.replace("{}", "")).1);
    assert_eq!((&with["drawing"], &with["page"]), (&without["drawing"], &without["page"]));
}

/// A file that only its hidden part makes unreadable is read without that part.
#[test]
fn a_hidden_part_never_costs_the_picture() {
    let huge = r##"<path id="b" d="M0 0h1v1z" stroke="red" stroke-dasharray="3" stroke-dashoffset="1e39" {}/>"##;
    let of = |look: &str| format!(r##"{HEAD}<rect id="a" width="9" height="9"/>{}</svg>"##, huge.replace("{}", look));
    let fonts = Fonts::new([]);
    assert!(parts(of("").as_bytes(), &fonts, Size::Any).is_err());
    let made = parts(of(r#"display="none""#).as_bytes(), &fonts, Size::Any).unwrap();
    let told = serde_json::from_str(&made.json).unwrap();
    assert!(nodes(&told).iter().any(|n| id(&told, n) == Some("a")));
}

/// Noise that a refused filter would make is never drawn, nor counted against what may be: here it would be over a
/// hundred million pixels of nine octaves.
#[test]
fn noise_of_a_refused_filter_costs_nothing() {
    let filters: String = (0..30)
        .map(|i| {
            format!(
                r##"<filter id="n{i}"><feTurbulence baseFrequency="0.0{i}1" numOctaves="9"/><feMorphology radius="3"/>
                </filter><rect id="r{i}" width="2000" height="2000" filter="url(#n{i})"/>"##
            )
        })
        .collect();
    let since = std::time::Instant::now();
    let made = noisy(&format!(r#"{filters}{GRAIN}"#));
    assert!(made.images.len() == 1 && since.elapsed().as_secs() < 10, "{:?}", since.elapsed());
}

const GRAIN: &str = r##"<filter id="g"><feTurbulence baseFrequency="0.5"/></filter>
<rect id="seen" width="50" height="50" filter="url(#g)"/>"##;

fn noisy(body: &str) -> Parts {
    let file = format!(r##"<svg xmlns="http://www.w3.org/2000/svg" width="9000" height="9000">{body}</svg>"##);
    parts(file.as_bytes(), &Fonts::new([]), Size::Any).unwrap()
}

/// What a file may hold in all is not used up by what it hides.
#[test]
fn hidden_parts_give_way_to_what_is_seen() {
    let hidden: String = (1..10)
        .map(|i| {
            format!(
                r##"<filter id="n{i}"><feTurbulence baseFrequency="0.{i}"/></filter>
                <rect width="9000" height="9000" filter="url(#n{i})" display="none"/>"##
            )
        })
        .collect();
    let made = noisy(&(hidden + GRAIN));
    let told: Value = serde_json::from_str(&made.json).unwrap();
    assert_eq!(made.images.len(), 1);
    assert_eq!(told["remarks"].as_array().unwrap().iter().filter(|r| r["code"] == "refused").count(), 0);
    assert!(made.json.contains("hidden parts left out"));
}

#[test]
fn a_pattern_of_hidden_parts_only_is_none() {
    let (_, told) = read(
        r##"<pattern id="p" width="9" height="9"><g><rect width="9" height="9" display="none"/></g></pattern>
        <rect id="a" width="9" height="9" fill="url(#p) red"/>"##,
    );
    let a = nodes(&told).iter().find(|n| id(&told, n) == Some("a")).unwrap();
    assert_eq!(a["properties"]["FillColor"], serde_json::json!([1.0, 0.0, 0.0]));
}

#[test]
fn a_shape_is_as_large_with_a_pattern_as_without() {
    let drawing = |paint: &str| {
        read(&format!(
            r##"<pattern id="p" width="10" height="10" patternUnits="userSpaceOnUse"><circle cx="5" cy="5" r="3" fill="red" stroke="blue"/></pattern>
            <rect x="5" width="90" height="50" {paint}/>"##
        ))
        .1["drawing"]
            .clone()
    };
    let plain = drawing(r#"fill="red""#);
    assert_eq!(drawing(r##"fill="url(#p)""##), plain);
    assert_eq!(drawing(r##"fill="none" stroke="url(#p)" stroke-width="8""##), plain);
}

#[test]
fn a_file_that_hides_all_of_itself_has_its_parts() {
    let file = HEAD.replace("<svg", r#"<svg display="none""#) + r#"<rect id="a" width="9" height="9"/></svg>"#;
    let made = parts(file.as_bytes(), &Fonts::new([]), Size::Any).unwrap();
    let told = serde_json::from_str(&made.json).unwrap();
    assert_eq!(hidden(&told).1, ["a"]);
}

#[test]
fn a_line_keeps_its_widths() {
    let line = |more: &str| format!(r##"<path id="line" fill="none" stroke="#000" stroke-width="4" {more} d="M10 10C20 10 30 20 40 20L60 20"/>"##);
    let (_, told) = read(&line(r#"data-widths="0 .5 1 1.5 0.25""#));
    let one = nodes(&told).iter().find(|n| id(&told, n) == Some("line")).unwrap();
    assert_eq!(told["widths"], serde_json::json!([[one["outline"], [0.0, 0.5, 1.0, 1.5, 0.25]]]));
    assert!(told["remarks"].as_array().unwrap().is_empty());
    // What can't be kept is said.
    for (more, said) in [
        (r#"data-widths="1 2""#, "one for each point"),
        (r#"data-widths="1 1 1 1 -1""#, "one for each point"),
        (r#"data-widths="0 .5 1 1.5 0.25" stroke-dasharray="3""#, "dashed or stretched"),
        (r#"data-widths="0 .5 1 1.5 0.25" transform="scale(1 2)""#, "dashed or stretched"),
    ] {
        let (_, told) = read(&line(more));
        assert!(told.get("widths").is_none(), "{more}");
        assert!(told["remarks"].to_string().contains(said), "{more}: {}", told["remarks"]);
    }
}
