//! A picture as shapes: what comes out shows what went in, wherever a pixel's middle is.
use kurbo::{BezPath, Point, Shape};
use palladion_vector::svg::{Fonts, import};
use palladion_vector::trace::{Colors, Options, Where, trace};

type Rgba = [u8; 4];

const RED: Rgba = [200, 40, 30, 255];
const BLUE: Rgba = [40, 70, 190, 255];
const CREAM: Rgba = [240, 225, 190, 255];
const INK: Rgba = [40, 25, 20, 255];
const NONE: Rgba = [0; 4];

/// A PNG file of `at` over each pixel's surface, sixteen places of it.
fn png(w: u32, h: u32, at: impl Fn(f64, f64) -> Rgba) -> Vec<u8> {
    let mut pixels = Vec::new();
    for y in 0..h {
        for x in 0..w {
            let mut sum = [0.0; 4];
            for k in 0..16 {
                let c = at(f64::from(x) + (f64::from(k % 4) + 0.5) / 4.0, f64::from(y) + (f64::from(k / 4) + 0.5) / 4.0);
                let a = f64::from(c[3]) / 255.0;
                (0..3).for_each(|i| sum[i] += f64::from(c[i]) * a);
                sum[3] += a;
            }
            let a: f64 = sum[3];
            pixels.extend([0, 1, 2].map(|i| if a > 0.0 { (sum[i] / a).round() as u8 } else { 0 }));
            pixels.push((a / 16.0 * 255.0).round() as u8);
        }
    }
    file(w, h, &pixels)
}

fn file(w: u32, h: u32, pixels: &[u8]) -> Vec<u8> {
    let mut out = Vec::new();
    let mut encoder = png::Encoder::new(&mut out, w, h);
    encoder.set_color(png::ColorType::Rgba);
    encoder.write_header().unwrap().write_image_data(pixels).unwrap();
    out
}

#[derive(Debug)]
struct Drawn {
    id: String,
    class: String,
    color: [u8; 3],
    width: Option<f64>,
    path: BezPath,
}

/// The paths of a traced file.
fn drawn(svg: &str) -> Vec<Drawn> {
    let one = |line: &str| {
        let of = |name: &str| line.split_once(&format!(" {name}=\"")).map(|(_, rest)| rest.split('"').next().unwrap().to_string());
        let width = of("stroke-width").map(|w| w.parse().unwrap());
        let color = u32::from_str_radix(&of(if width.is_some() { "stroke" } else { "fill" }).unwrap()[1..], 16).unwrap();
        let color = [16, 8, 0].map(|by| (color >> by) as u8);
        Drawn { id: of("id").unwrap(), class: of("class").unwrap(), color, width, path: BezPath::from_svg(&of("d").unwrap()).unwrap() }
    };
    svg.lines().filter(|l| l.trim_start().starts_with("<path")).map(one).collect()
}

fn near(a: [u8; 3], b: Rgba) -> bool {
    (0..3).all(|i| a[i].abs_diff(b[i]) < 14)
}

/// The colour the areas show at a point: the last that has it.
fn seen(all: &[Drawn], p: Point) -> Option<[u8; 3]> {
    all.iter().rev().find(|d| d.width.is_none() && d.path.winding(p) != 0).map(|d| d.color)
}

fn disc(x: f64, y: f64, cx: f64, cy: f64, r: f64) -> bool {
    (x - cx).hypot(y - cy) < r
}

/// Two halves that touch, an eye in one of them, and a hole through the other.
fn face(x: f64, y: f64) -> Rgba {
    match () {
        () if !disc(x, y, 60.0, 50.0, 44.0) || disc(x, y, 80.0, 40.0, 8.0) => NONE,
        () if disc(x, y, 42.0, 45.0, 4.5) => INK,
        () if disc(x, y, 40.0, 45.0, 11.0) => CREAM,
        () if x < 60.0 + 8.0 * (y / 9.0).sin() => RED,
        () => BLUE,
    }
}

#[test]
fn what_is_seen_is_what_was_painted() {
    let svg = trace(&png(120, 100, face), &Options { lines: Some(false), ..Options::default() }).unwrap();
    let all = drawn(&svg);
    assert_eq!(all.len(), 4, "{svg}");
    let (mut off, mut open) = (0, 0);
    for y in 0..200 {
        for x in 0..240 {
            let (x, y) = (f64::from(x) / 2.0 + 0.25, f64::from(y) / 2.0 + 0.25);
            let (want, got) = (face(x, y), seen(&all, Point::new(x, y)));
            off += usize::from(got.map_or(want[3] != 0, |c| want[3] == 0 || !near(c, want)));
            // A seam: the ground between two areas that touch.
            open += usize::from(got.is_none() && disc(x, y, 60.0, 50.0, 43.0) && !disc(x, y, 80.0, 40.0, 9.0));
        }
    }
    assert_eq!(open, 0);
    assert!(off < 200, "{off} of 48,000 places");
}

#[test]
fn an_area_goes_on_beneath_what_lies_in_it_and_beside_it() {
    let all = drawn(&trace(&png(120, 100, face), &Options { lines: Some(false), ..Options::default() }).unwrap());
    let of = |c: Rgba| all.iter().find(|d| near(d.color, c)).unwrap();
    let eye = Point::new(42.0, 45.0);
    assert!([RED, CREAM, INK].iter().all(|&c| of(c).path.winding(eye) != 0));
    // Of the two halves one reaches under the other all along their border.
    let (red, blue) = (of(RED), of(BLUE));
    let both = |x: f64, y: f64| [red, blue].iter().all(|d| d.path.winding(Point::new(x, y)) != 0);
    for y in 20..80 {
        let (y, x) = (f64::from(y), 60.0 + 8.0 * (f64::from(y) / 9.0).sin());
        assert!((-10..=10).any(|k| both(x + f64::from(k) * 0.5, y)), "at {y}");
    }
    assert!(of(BLUE).path.winding(Point::new(80.0, 40.0)) == 0, "the hole is one");
}

#[test]
fn what_a_ring_goes_round_shows_through() {
    let ring = |x: f64, y: f64| match (x - 60.0).hypot(y - 50.0) {
        r if (12.0..22.0).contains(&r) => BLUE,
        r if (22.0..45.0).contains(&r) => RED,
        _ => NONE,
    };
    let flat = Options { lines: Some(false), ..Options::default() };
    let all = drawn(&trace(&png(120, 100, ring), &flat).unwrap());
    assert!(seen(&all, Point::new(60.0, 50.0)).is_none());
    assert!((0..60).all(|k| seen(&all, Point::new(60.0 + 13.0 + f64::from(k) / 2.0, 50.0)).is_some()));
    let red = all.iter().find(|d| near(d.color, RED)).unwrap();
    assert!(red.path.winding(Point::new(60.0 + 20.5, 50.0)) != 0, "it goes on beneath the ring");
}

#[test]
fn a_speck_at_any_edge_goes_to_what_is_around_it() {
    for (x0, y0) in [(0.0, 40.0), (97.0, 40.0), (40.0, 0.0), (40.0, 97.0)] {
        let page = |x: f64, y: f64| {
            let speck = (x0..x0 + 3.0).contains(&x) && (y0..y0 + 3.0).contains(&y);
            if speck || (30.0..60.0).contains(&x) && (30.0..60.0).contains(&y) { INK } else { [255; 4] }
        };
        let all = drawn(&trace(&png(100, 100, page), &Options { lines: Some(false), ..Options::default() }).unwrap());
        assert_eq!(seen(&all, Point::new(x0 + 1.5, y0 + 1.5)), Some([255; 3]), "{x0}, {y0}");
    }
}

/// A cloth with three lines on it, one of them half as wide, and its outline.
fn cloth(x: f64, y: f64) -> Rgba {
    let on = |at: f64, half: f64| (x - at - 6.0 * (y / 30.0).sin()).abs() < half && (30.0..170.0).contains(&y);
    let edge = [x - 20.0, 220.0 - x, y - 15.0, 185.0 - y].into_iter().fold(f64::MAX, f64::min);
    match () {
        () if edge < -1.5 => NONE,
        () if edge < 1.5 || on(70.0, 1.5) || on(120.0, 1.5) || on(170.0, 0.8) => INK,
        () if x < 100.0 => CREAM,
        () => RED,
    }
}

#[test]
fn drawn_lines_become_strokes_along_their_middle() {
    let svg = trace(&png(240, 200, cloth), &Options::default()).unwrap();
    let all = drawn(&svg);
    let lines: Vec<&Drawn> = all.iter().filter(|d| d.width.is_some()).collect();
    for (at, wide) in [(70.0, 3.0), (120.0, 3.0), (170.0, 1.6)] {
        let l = lines.iter().find(|l| {
            let b = l.path.bounding_box();
            b.x0 > at - 12.0 && b.x1 < at + 12.0 && b.height() > 120.0
        });
        let l = l.unwrap_or_else(|| panic!("no line at {at}: {svg}"));
        assert!((l.width.unwrap() - wide).abs() < 0.7, "{at}: {:?}", l.width);
        assert!(near(l.color, INK) || wide < 2.0, "{:?}", l.color);
        for p in l.path.elements().iter().filter_map(kurbo::PathEl::end_point) {
            assert!((p.x - at - 6.0 * (p.y / 30.0).sin()).abs() < 0.8, "{p:?}");
        }
    }
    let areas: Vec<&Drawn> = all.iter().filter(|d| d.width.is_none()).collect();
    assert_eq!(areas.len(), 2, "the cloth goes on under its lines: {svg}");
    let cream = areas.iter().find(|a| near(a.color, CREAM)).unwrap();
    let in_cream = lines.iter().find(|l| (l.path.bounding_box().center().x - 70.0).abs() < 10.0).unwrap();
    assert!(in_cream.class.split(' ').any(|c| c == format!("beside-{}", cream.id)), "{}", in_cream.class);
    // The outline is drawn on the areas' edge.
    assert!(seen(&all, Point::new(20.6, 100.0)).is_some() && seen(&all, Point::new(18.0, 100.0)).is_none());
}

#[test]
fn a_line_that_swells_says_how_wide_it_is_where() {
    let wide = |x: f64| 1.0 + 7.0 * (1.0 - ((x - 150.0) / 130.0).powi(2)).max(0.0);
    let brush = |x: f64, y: f64| {
        let at = 60.0 + 10.0 * (x / 50.0).sin();
        let on = (20.0..280.0).contains(&x) && (y - at).abs() < 0.5 * wide(x);
        // Beside it, thinner and even, another.
        if on || (y - 100.0).abs() < 1.5 && (20.0..280.0).contains(&x) { INK } else { CREAM }
    };
    let svg = trace(&png(300, 130, brush), &Options { lines: Some(true), ..Options::default() }).unwrap();
    let said: Vec<&str> = svg.lines().filter(|l| l.contains("data-widths")).collect();
    assert_eq!(said.len(), 1, "{svg}");
    let shares = said[0].split_once("data-widths=\"").unwrap().1.split('"').next().unwrap();
    let shares: Vec<f64> = shares.split(' ').map(|s| s.parse().unwrap()).collect();
    let line = drawn(said[0]).remove(0);
    let mut points = Vec::new();
    for e in line.path.elements() {
        match *e {
            kurbo::PathEl::MoveTo(p) => points.push(p),
            kurbo::PathEl::CurveTo(a, b, c) => points.extend([a, b, c]),
            other => panic!("{other:?}"),
        }
    }
    assert_eq!(points.len(), shares.len());
    for (p, share) in points.iter().zip(&shares).step_by(3) {
        let (got, want) = (share * line.width.unwrap(), wide(p.x));
        assert!((got - want).abs() < 0.9, "{p:?}: {got} is not {want}: {svg}");
    }
}

#[test]
fn a_line_along_a_dark_area_keeps_its_width() {
    // From 120 to 180 it runs along the upper edge of something as dark, where nobody can say how wide it is.
    let ink = |x: f64, y: f64| {
        let on = (20.0..280.0).contains(&x) && (y - 60.0).abs() < 2.5;
        if on || (120.0..180.0).contains(&x) && (60.0..100.0).contains(&y) { INK } else { CREAM }
    };
    let svg = trace(&png(300, 130, ink), &Options { lines: Some(true), ..Options::default() }).unwrap();
    for l in svg.lines().filter(|l| l.contains("data-widths")) {
        let shares = l.split_once("data-widths=\"").unwrap().1.split('"').next().unwrap();
        assert!(shares.split(' ').all(|s| s.parse::<f64>().unwrap() < 1.3), "{l}");
    }
}

#[test]
fn a_dotted_line_is_drawn_through() {
    let cloth = |x: f64, y: f64| {
        let at = 100.0 + 12.0 * (x / 60.0).sin();
        // Dots of five pixels, some farther apart.
        let on = x % 9.0 < 5.0 && !(150.0..162.0).contains(&x);
        if on && (y - at).abs() < 1.3 && (20.0..380.0).contains(&x) { INK } else { CREAM }
    };
    let all = drawn(&trace(&png(400, 200, cloth), &Options { lines: Some(true), ..Options::default() }).unwrap());
    let lines: Vec<&Drawn> = all.iter().filter(|d| d.width.is_some()).collect();
    // Forty dots, which come out as a few long lines.
    let long: f64 = lines.iter().map(|l| l.path.bounding_box().width()).sum();
    assert!(lines.len() < 4 && (200.0..365.0).contains(&long), "{long}: {lines:?}");
}

#[test]
fn soft_edges_leave_no_rim() {
    // A pixel's width of green between red and cream, as where every pixel was given its nearest colour.
    let rim = |x: f64, y: f64| match (x - 60.0).hypot(y - 50.0) {
        r if r < 30.0 => RED,
        r if r < 31.4 => [60, 200, 60, 255],
        _ => CREAM,
    };
    let svg = trace(&png(120, 100, rim), &Options { lines: Some(false), ..Options::default() }).unwrap();
    assert_eq!(drawn(&svg).len(), 2, "{svg}");
}

#[test]
fn flat_art_has_no_lines_unless_asked() {
    let wedge = |x: f64, y: f64| if (y - 50.0).abs() < x / 18.0 { INK } else if disc(x, y, 60.0, 50.0, 48.0) { CREAM } else { NONE };
    let picture = png(120, 100, wedge);
    assert!(drawn(&trace(&picture, &Options::default()).unwrap()).iter().all(|d| d.width.is_none()));
    assert!(drawn(&trace(&picture, &Options { lines: Some(true), ..Options::default() }).unwrap()).iter().any(|d| d.width.is_some()));
}

#[test]
fn colours_paper_and_a_crop_are_the_authors() {
    let paper = |x: f64, y: f64| if face(x, y)[3] == 0 { [255; 4] } else { face(x, y) };
    let picture = png(120, 100, paper);
    let flat = Options { lines: Some(false), ..Options::default() };
    assert!(seen(&drawn(&trace(&picture, &flat).unwrap()), Point::new(2.0, 2.0)).is_some());
    let without = Options { ground: Some([255; 3]), ..flat.clone() };
    let all = drawn(&trace(&picture, &without).unwrap());
    assert!(seen(&all, Point::new(2.0, 2.0)).is_none());
    assert!(seen(&all, Point::new(80.0, 40.0)).is_some(), "white that paper doesn't reach stays");
    let two = Options { colors: Colors::These(vec![[250, 0, 0], [0, 0, 250]]), ..without.clone() };
    assert!(drawn(&trace(&picture, &two).unwrap()).iter().all(|d| [[250, 0, 0], [0, 0, 250]].contains(&d.color)));
    let most = drawn(&trace(&picture, &Options { colors: Colors::Most(2), ..without.clone() }).unwrap());
    let colors: std::collections::HashSet<_> = most.iter().map(|d| d.color).collect();
    assert_eq!(colors.len(), 2);
    let part = trace(&picture, &Options { crop: Some([20, 25, 40, 40]), ..without.clone() }).unwrap();
    assert!(part.contains(r#"width="40" height="40""#));
    assert!(near(seen(&drawn(&part), Point::new(22.0, 20.0)).unwrap(), INK));
    let wrong = trace(&picture, &Options { crop: Some([100, 0, 40, 40]), ..without }).unwrap_err();
    assert!(wrong.contains("120 by 100"), "{wrong}");
}

#[test]
fn parts_are_boxes_or_colours_of_another_picture() {
    let picture = png(120, 100, face);
    let flat = Options { lines: Some(false), ..Options::default() };
    let eye = Options { parts: vec![("eye".into(), Where::Box([26.0, 32.0, 28.0, 28.0]))], ..flat.clone() };
    let svg = trace(&picture, &eye).unwrap();
    let (before, inside) = svg.split_once("<g id=\"eye\">").unwrap();
    assert_eq!((before.matches("<path").count(), inside.matches("<path").count()), (2, 2));
    // The red half in two, above and below.
    let label = |_: f64, y: f64| if y < 50.0 { [255, 0, 0, 255] } else { [0, 255, 0, 255] };
    let labels = png(120, 100, label);
    let parts = vec![("low".into(), Where::Color([0, 255, 0])), ("high".into(), Where::Color([255, 0, 0]))];
    let svg = trace(&picture, &Options { parts, labels: Some(&labels), ..flat.clone() }).unwrap();
    let (low, high) = svg.split_once("<g id=\"high\">").unwrap();
    let red = |s: &str| drawn(s).into_iter().find(|d| near(d.color, RED)).unwrap().path.bounding_box();
    // The upper part lies over the lower, which goes on beneath it.
    assert!((red(high).y1 - 50.0).abs() < 1.0 && red(low).y0 < 49.0 && red(low).y0 > 40.0, "{} {}", red(high), red(low));
    let other = png(60, 50, label);
    let wrong = trace(&picture, &Options { labels: Some(&other), ..flat }).unwrap_err();
    assert!(wrong.contains("60 by 50"), "{wrong}");
}

#[test]
fn any_picture_gives_a_file_that_can_be_read() {
    let mut seed = 7u64;
    let mut next = move |n: u64| {
        seed = seed.wrapping_mul(6_364_136_223_846_793_005).wrapping_add(1_442_695_040_888_963_407);
        (seed >> 33) % n
    };
    let fonts = Fonts::new([]);
    let mut drawings = 0;
    for round in 0..400 {
        let (w, h) = (1 + next(24) as u32, 1 + next(24) as u32);
        let block = 1 + next(5) as u32;
        let few: Vec<Rgba> = (0..2 + next(5)).map(|_| [next(256) as u8, next(256) as u8, next(256) as u8, [0, 90, 255, 255][next(4) as usize]]).collect();
        let cells: Vec<Rgba> = (0..24 * 24).map(|_| few[next(few.len() as u64) as usize]).collect();
        let at = |x: u32, y: u32| cells[(y / block * 24 + x / block) as usize];
        let pixels: Vec<u8> = (0..h).flat_map(|y| (0..w).map(move |x| (x, y))).flat_map(|(x, y)| at(x, y)).collect();
        let picture = file(w, h, &pixels);
        for lines in [Some(true), Some(false), None] {
            let options = Options { lines, tolerance: [0.3, 0.6, 3.0][round % 3], ..Options::default() };
            let Ok(svg) = trace(&picture, &options) else { continue };
            drawings += 1;
            assert!(!svg.contains("NaN") && !svg.contains("inf"), "{svg}");
            assert_eq!(svg, trace(&picture, &options).unwrap(), "the same picture, another file");
            let read = import(svg.as_bytes(), &fonts).unwrap_or_else(|e| panic!("{e}\n{svg}"));
            assert!(read.reports.is_empty(), "{:?}\n{svg}", read.reports);
        }
    }
    assert!(drawings > 400, "{drawings}");
}

#[test]
fn what_is_no_picture_is_refused() {
    let none = Options::default();
    assert!(trace(b"<svg/>", &none).unwrap_err().contains("no PNG"));
    assert!(trace(&png(8, 8, |_, _| RED)[..40], &none).is_err());
    assert!(trace(&png(8, 8, |_, _| NONE), &none).unwrap_err().contains("transparent"));
}
