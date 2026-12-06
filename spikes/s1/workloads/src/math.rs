//! W-math-synthetic: a typical 3Blue1Brown / Manim CE mathematics scene, 1920x1080, 120 frames at 60 fps.
//! Manim's frame is 14.22 x 8 units; 1 Manim unit = 135 canvas units.
use crate::geom::{self, f, hex, StrokeStyle};
use crate::pdl::{Affine, DisplayList, Draw, Layer, Paint, PathData};
use serde_json::json;

const U: f64 = 135.0;
const FRAMES: u32 = 120;

fn mx(x: f64) -> f64 {
    960.0 + U * x
}
fn my(y: f64) -> f64 {
    540.0 - U * y
}

// Manim CE palette
const WHITE: &str = "#FFFFFF";
const BLUE_C: &str = "#58C4DD";
const BLUE_D: &str = "#29ABCA";
const BLUE_E: &str = "#236B8E";
const YELLOW_C: &str = "#F7D96F";
const GREEN_C: &str = "#83C167";
const RED_C: &str = "#FC6255";
const TEAL_C: &str = "#5CD0B3";
const GOLD_C: &str = "#F0AC5F";
const PURPLE_C: &str = "#9A72AC";

fn col(h: &str, a: f64) -> [u8; 4] {
    let mut c = hex(h);
    c[3] = (a * 255.0).round() as u8;
    c
}

fn stroke(p: &PathData, w: f64, c: [u8; 4], style: StrokeStyle) -> Draw {
    let st = StrokeStyle { width: w, ..style };
    Draw { stroke_width: Some(w as f32), ..Draw::fill(geom::stroke(p, &st), Paint::solid(c)) }
}

fn line(x0: f64, y0: f64, x1: f64, y1: f64) -> PathData {
    geom::polyline(&[(x0, y0), (x1, y1)], false)
}

/// Manim Arrow: a stroked shaft and a filled triangular tip (separate submobjects).
fn arrow(out: &mut Vec<Draw>, a: (f64, f64), b: (f64, f64), w: f64, tip: f64, c: [u8; 4]) {
    let (dx, dy) = (b.0 - a.0, b.1 - a.1);
    let l = (dx * dx + dy * dy).sqrt();
    let (ux, uy) = (dx / l, dy / l);
    let base = (b.0 - ux * tip, b.1 - uy * tip);
    out.push(stroke(&line(a.0, a.1, base.0 + ux * 0.5, base.1 + uy * 0.5), w, c, StrokeStyle::new(w).butt()));
    let hw = tip * 0.5;
    out.push(Draw::fill(geom::polyline(&[b, (base.0 - uy * hw, base.1 + ux * hw), (base.0 + uy * hw, base.1 - ux * hw)], true), Paint::solid(c)));
}

struct Text {
    draws: Vec<Draw>,
    w: f64,
    h: f64,
}

fn tex(body: &str, size: f64) -> Text {
    let s = crate::typst::typeset(body, size, "white");
    Text { draws: s.draws, w: s.width, h: s.height }
}

/// Place a typeset block with its top-left at (x, y), scaled by k.
fn place(t: &Text, x: f64, y: f64, k: f64) -> Vec<Draw> {
    let m = Affine::translate(x, y).mul(&Affine::scale(k));
    t.draws.iter().map(|d| Draw { local: m.mul(&d.local), ..d.clone() }).collect()
}

fn ease(t: f64) -> f64 {
    // Manim's smooth rate function (sigmoid-ish); smoothstep is close enough
    t * t * (3.0 - 2.0 * t)
}

pub fn build() {
    let mut dl = DisplayList::new(1920.0, 1080.0, 60.0, FRAMES, [0, 0, 0, 255]);
    let t = |fr: u32| fr as f64 / (FRAMES - 1) as f64;
    // camera: slow zoom-in toward a point right of centre plus a pan
    let cam = move |fr: u32| {
        let s = 1.0 + 0.10 * ease(t(fr));
        Affine::translate(960.0, 540.0).mul(&Affine::scale(s)).mul(&Affine::translate(-960.0 - 70.0 * t(fr), -540.0 + 30.0 * t(fr)))
    };
    let g_cam = dl.add_group_fn(|fr| (cam(fr), 1.0));
    // vector field fades from 0.55 to 0.12
    let g_field = dl.add_group_fn(|fr| (cam(fr), (0.45 - 0.35 * ease(t(fr))) as f32));
    // one equation translates and scales
    let eq_anim = move |fr: u32| {
        let e = ease(t(fr));
        Affine::translate(-0.0 + 520.0 * e, 0.0 + 260.0 * e).mul(&Affine::about(Affine::scale(1.0 + 0.45 * e), 60.0, 150.0))
    };
    let g_eq = dl.add_group_fn(|fr| (cam(fr).mul(&eq_anim(fr)), 1.0));
    // dot moving along the blue curve
    let fblue = |x: f64| 1.5 * (1.2 * x).sin();
    let dot_x = move |fr: u32| -6.0 + 12.0 * t(fr);
    let g_dot = dl.add_group_fn(|fr| (cam(fr).mul(&Affine::translate(mx(dot_x(fr)), my(fblue(dot_x(fr))))), 1.0));
    // rotating square
    let sq_c = (mx(-6.0), my(-1.9));
    let g_sq = dl.add_group_fn(|fr| (cam(fr).mul(&Affine::translate(sq_c.0, sq_c.1)).mul(&Affine::rotate_deg(90.0 * ease(t(fr)))), 1.0));
    // fading annotation (circle + arrow + label)
    let g_fade = dl.add_group_fn(|fr| (cam(fr), (1.0 - ease(t(fr))) as f32));

    let mut statics: Vec<Draw> = vec![];
    // ---- NumberPlane: faded minor lines, then major lines, then axes
    let (xr, yr) = (7.5, 4.5);
    for k in -15..=15 {
        let x = k as f64 * 0.5;
        let major = k % 2 == 0;
        if k == 0 {
            continue;
        }
        let (w, c) = if major { (2.0, col(BLUE_D, 1.0)) } else { (1.0, col(BLUE_D, 0.5)) };
        statics.push(stroke(&line(mx(x), my(yr), mx(x), my(-yr)), w, c, StrokeStyle::new(w).butt()));
    }
    for k in -9..=9 {
        let y = k as f64 * 0.5;
        let major = k % 2 == 0;
        if k == 0 {
            continue;
        }
        let (w, c) = if major { (2.0, col(BLUE_D, 1.0)) } else { (1.0, col(BLUE_D, 0.5)) };
        statics.push(stroke(&line(mx(-xr), my(y), mx(xr), my(y)), w, c, StrokeStyle::new(w).butt()));
    }
    // reorder: minor lines first (Manim draws faded lines beneath)
    statics.sort_by_key(|d| (d.stroke_width.unwrap_or(0.0) > 1.5) as u8);
    let n_grid = statics.len();
    for d in statics.drain(..) {
        dl.draw(d, g_cam);
    }

    // ---- vector field (ArrowVectorField of a rotational field), coloured by magnitude
    let ramp = [hex(BLUE_E), hex(GREEN_C), hex(YELLOW_C), hex(RED_C)];
    let mut field = vec![];
    let mut n_arrows = 0;
    for j in -8..=8 {
        for i in -14..=14 {
            let (x, y) = (i as f64 * 0.5, j as f64 * 0.5);
            let (vx, vy) = (-y * 0.35 + 0.15 * (x * 0.8).sin(), x * 0.35 - 0.1 * y);
            let m = (vx * vx + vy * vy).sqrt();
            if m < 0.05 {
                continue;
            }
            let len = (0.42 * m / (1.0 + m)).max(0.12) / 0.42 * 0.42;
            let (ux, uy) = (vx / m * len, vy / m * len);
            let tt = (m / 2.2).min(1.0) * 3.0;
            let k = (tt.floor() as usize).min(2);
            let fr = tt - k as f64;
            let c0 = ramp[k];
            let c1 = ramp[k + 1];
            let c = [0, 1, 2].map(|i| (c0[i] as f64 + (c1[i] as f64 - c0[i] as f64) * fr).round() as u8);
            arrow(&mut field, (mx(x - ux / 2.0), my(y - uy / 2.0)), (mx(x + ux / 2.0), my(y + uy / 2.0)), 2.5, 11.0, [c[0], c[1], c[2], 255]);
            n_arrows += 1;
        }
    }
    for d in field {
        dl.draw(d, g_field);
    }

    // ---- axes with ticks and numbers
    let mut axes = vec![];
    arrow(&mut axes, (mx(-7.3), my(0.0)), (mx(7.3), my(0.0)), 2.0, 20.0, hex(WHITE));
    arrow(&mut axes, (mx(0.0), my(-4.2)), (mx(0.0), my(4.2)), 2.0, 20.0, hex(WHITE));
    let mut numbers = 0;
    for i in -6..=6 {
        if i == 0 {
            continue;
        }
        axes.push(stroke(&line(mx(i as f64), my(0.0) - 13.5, mx(i as f64), my(0.0) + 13.5), 2.0, hex(WHITE), StrokeStyle::new(2.0).butt()));
        let n = tex(&format!("${i}$"), 28.0);
        axes.extend(place(&n, mx(i as f64) - n.w / 2.0, my(0.0) + 22.0, 1.0));
        numbers += 1;
    }
    for j in -3..=3 {
        if j == 0 {
            continue;
        }
        axes.push(stroke(&line(mx(0.0) - 13.5, my(j as f64), mx(0.0) + 13.5, my(j as f64)), 2.0, hex(WHITE), StrokeStyle::new(2.0).butt()));
        let n = tex(&format!("${j}$"), 28.0);
        axes.extend(place(&n, mx(0.0) - 24.0 - n.w, my(j as f64) - n.h / 2.0, 1.0));
        numbers += 1;
    }
    for d in axes {
        dl.draw(d, g_cam);
    }

    // ---- translucent area under the Gaussian and Riemann rectangles
    let fgreen = |x: f64| 2.5 * (-x * x / 2.0).exp();
    let fyellow = |x: f64| 0.08 * x * x * x - 0.6 * x;
    let sample = |fun: &dyn Fn(f64) -> f64, a: f64, b: f64, n: usize| -> Vec<(f64, f64)> { (0..=n).map(|k| a + (b - a) * k as f64 / n as f64).map(|x| (mx(x), my(fun(x)))).collect() };
    let mut area = PathData::default();
    area.move_to(f(mx(-1.5), my(0.0)));
    area.line_to(f(mx(-1.5), my(fgreen(-1.5))));
    geom::smooth_through(&sample(&fgreen, -1.5, 1.5, 24), &mut area, false);
    area.line_to(f(mx(1.5), my(0.0)));
    area.close();
    dl.draw(Draw { opacity: 0.5, ..Draw::fill(area, Paint::solid(hex(GREEN_C))) }, g_cam);
    let mut n_riemann = 0;
    let dx = 0.125;
    let mut x = 2.0;
    while x < 4.99 {
        let h = fgreen(x + dx / 2.0);
        let r = geom::rect(mx(x), my(h), mx(x + dx), my(0.0));
        let fr = (x - 2.0) / 3.0;
        let c = [0, 1, 2].map(|i| (hex(BLUE_C)[i] as f64 * (1.0 - fr) + hex(GREEN_C)[i] as f64 * fr) as u8);
        dl.draw(Draw { opacity: 0.7, ..Draw::fill(r.clone(), Paint::solid([c[0], c[1], c[2], 255])) }, g_cam);
        dl.draw(stroke(&r, 1.0, hex("#000000"), StrokeStyle::new(1.0).miter()), g_cam);
        n_riemann += 1;
        x += dx;
    }

    // ---- three plotted functions, 4 px strokes
    let plot = |pts: Vec<(f64, f64)>| {
        let mut p = PathData::default();
        geom::smooth_through(&pts, &mut p, true);
        p
    };
    // yellow cubic is clipped to |y| <= 4
    let xmax_y = 4.62;
    for (pts, c) in [(sample(&fblue, -7.1, 7.1, 140), BLUE_C), (sample(&fyellow, -xmax_y, xmax_y, 90), YELLOW_C), (sample(&fgreen, -7.1, 7.1, 140), GREEN_C)] {
        dl.draw(stroke(&plot(pts), 4.0, hex(c), StrokeStyle::new(4.0)), g_cam);
    }

    // ---- shapes: vectors, circle, dots, square outline, arrows
    let mut shapes = vec![];
    arrow(&mut shapes, (mx(0.0), my(0.0)), (mx(2.0), my(1.0)), 6.0, 32.0, hex(YELLOW_C));
    arrow(&mut shapes, (mx(0.0), my(0.0)), (mx(-1.0), my(2.0)), 6.0, 32.0, hex(GREEN_C));
    shapes.push(stroke(&geom::circle(mx(-3.6), my(-1.9), 0.6 * U), 4.0, hex(RED_C), StrokeStyle::new(4.0)));
    shapes.push(Draw { opacity: 0.25, ..Draw::fill(geom::circle(mx(-3.6), my(-1.9), 0.6 * U), Paint::solid(hex(RED_C))) });
    shapes.push(stroke(&geom::rect(790.0, 700.0, 960.0, 850.0), 4.0, hex(TEAL_C), StrokeStyle::new(4.0).miter()));
    // intersection-ish markers along curves
    for &xx in &[-5.0, -3.0, -1.0, 1.0, 3.0, 5.0] {
        shapes.push(Draw::fill(geom::circle(mx(xx), my(fgreen(xx)), 0.08 * U), Paint::solid(hex(WHITE))));
        shapes.push(Draw::fill(geom::circle(mx(xx), my(fblue(xx)), 0.06 * U), Paint::solid(hex(BLUE_C))));
    }
    arrow(&mut shapes, (600.0, 820.0), (760.0, 720.0), 4.0, 24.0, hex(GOLD_C));
    for d in shapes {
        dl.draw(d, g_cam);
    }

    // ---- fading annotation
    let mut fade = vec![];
    fade.push(stroke(&geom::circle(mx(0.0), my(2.5), 0.45 * U), 4.0, hex(PURPLE_C), StrokeStyle::new(4.0)));
    arrow(&mut fade, (720.0, 200.0), (mx(-0.5), my(2.6)), 4.0, 24.0, hex(PURPLE_C));
    let lab = tex("$e^(-x^2 slash 2)$", 48.0);
    fade.extend(place(&lab, 560.0, 140.0, 1.0));
    for d in fade {
        dl.draw(d, g_fade);
    }

    // ---- rotating square (fill 0.5 + stroke)
    let s = 0.55 * U;
    let sq = geom::rect(-s, -s, s, s);
    dl.draw(Draw { opacity: 0.5, ..Draw::fill(sq.clone(), Paint::solid(hex(BLUE_C))) }, g_sq);
    dl.draw(stroke(&sq, 4.0, hex(BLUE_C), StrokeStyle::new(4.0).miter()), g_sq);

    // ---- equations (Typst, New Computer Modern Math) on Manim BackgroundRectangles
    let eqs: Vec<(&str, &str, f64)> = vec![
        ("gaussian", "$ integral_(-infinity)^infinity e^(-x^2) dif x = sqrt(pi) $", 60.0),
        ("fourier", "$ hat(f)(xi) = integral_(-infinity)^infinity f(x) e^(-2 pi i x xi) dif x $", 60.0),
        ("taylor", "$ e^x = sum_(n=0)^infinity x^n / n! = 1 + x + x^2/2! + x^3/3! + dots.c $", 58.0),
        ("quadratic", "$ x = (-b plus.minus sqrt(b^2 - 4 a c)) / (2 a) $", 62.0),
        ("maxwell", "$ nabla dot bold(E) &= rho / epsilon_0 & quad nabla dot bold(B) &= 0 \\ nabla times bold(E) &= - (partial bold(B)) / (partial t) & quad nabla times bold(B) &= mu_0 bold(J) + mu_0 epsilon_0 (partial bold(E)) / (partial t) $", 50.0),
        ("matrix", "$ mat(2, -1, 0; -1, 2, -1; 0, -1, 2) vec(x_1, x_2, x_3) = vec(1, 0, 1) $", 56.0),
        ("cauchy_schwarz", "$ abs(sum_(k=1)^n a_k b_k)^2 <= (sum_(k=1)^n a_k^2)(sum_(k=1)^n b_k^2) $", 56.0),
        ("euler", "$ e^(i pi) + 1 = 0 $", 66.0),
    ];
    // top-left positions (canvas units)
    let pos: Vec<(f64, f64)> = vec![(60.0, 255.0), (1180.0, 125.0), (60.0, 905.0), (1300.0, 300.0), (990.0, 715.0), (60.0, 455.0), (1050.0, 482.0), (60.0, 140.0)];
    let mut eq_meta = vec![];
    let mut n_glyphs = 0;
    for ((name, body, size), &(x, y)) in eqs.iter().zip(pos.iter()) {
        let t = tex(body, *size);
        let x = if *name == "maxwell" { 1890.0 - t.w } else { x };
        let anim = *name == "euler";
        let g = if anim { g_eq } else { g_cam };
        if anim {
            // a soft glow behind the animated equation (second filtered layer)
            dl.push(Layer::blur(g, 18.0));
            dl.draw(Draw { opacity: 0.55, ..Draw::fill(geom::rounded_rect(x - 10.0, y - 6.0, x + t.w + 10.0, y + t.h + 6.0, 16.0), Paint::solid(hex(BLUE_E))) }, g);
            dl.pop();
        }
        let b = 0.2 * U * 0.5;
        dl.draw(Draw { opacity: 0.75, ..Draw::fill(geom::rect(x - b, y - b, x + t.w + b, y + t.h + b), Paint::solid(hex("#000000"))) }, g);
        let ds = place(&t, x, y, 1.0);
        n_glyphs += ds.len();
        for d in ds {
            dl.draw(d, g);
        }
        eq_meta.push(json!({"name": name, "typst": body, "size_pt": size, "box_units": [x, y, t.w, t.h], "approx_cap_height_units": (size * 0.683 * 10.0).round() / 10.0, "group": g}));
    }
    // ---- title
    let title = tex("Fourier Analysis", 104.0);
    let tx = 960.0 - title.w / 2.0;
    dl.draw(Draw { opacity: 0.75, ..Draw::fill(geom::rect(tx - 14.0, 14.0, tx + title.w + 14.0, 30.0 + title.h), Paint::solid(hex("#000000"))) }, g_cam);
    let tds = place(&title, tx, 22.0, 1.0);
    n_glyphs += tds.len();
    for d in tds {
        dl.draw(d, g_cam);
    }

    // ---- moving dot with a blurred glow layer underneath
    dl.push(Layer::blur(g_dot, 10.0));
    dl.draw(Draw { opacity: 0.9, ..Draw::fill(geom::circle(0.0, 0.0, 26.0), Paint::solid(hex(YELLOW_C))) }, g_dot);
    dl.pop();
    dl.draw(Draw::fill(geom::circle(0.0, 0.0, 0.1 * U), Paint::solid(hex(YELLOW_C))), g_dot);

    crate::finish(&dl, "W-math-synthetic", json!({
        "purpose": "synthetic 3Blue1Brown / Manim CE-look mathematics scene with Typst-typeset equations (kept to exercise Typst glyph outlines; W-math.pdl is the real-scene capture)",
        "composition": {
            "number_plane": format!("{n_grid} grid lines: major every Manim unit (BLUE_D, 2 units wide), faded minor lines at half units (1 unit wide, opacity 0.5)"),
            "vector_field": format!("{n_arrows} arrows (stroked shaft + filled tip each), coloured by magnitude, in a group whose opacity fades 0.55 -> 0.12"),
            "axes": format!("x/y axes with arrow tips, ticks, {numbers} Typst tick numbers (28 pt)"),
            "plots": "three functions (1.5 sin 1.2x, 0.08x^3 - 0.6x, 2.5 exp(-x^2/2)) as 4-unit round-cap strokes over Catmull-Rom cubics",
            "regions": format!("area under the Gaussian on [-1.5, 1.5] at fill opacity 0.5; {n_riemann} Riemann rectangles (fill opacity 0.7 + 1-unit black outline)"),
            "shapes": "two vectors, circle (stroke + 0.25 fill), rectangle, 12 dots, an arrow, rotating square (0.5 fill + stroke), fading circle/arrow/label",
            "equations": eq_meta,
            "title": "\"Fourier Analysis\", New Computer Modern 104 pt (cap height ~ 71 units)",
            "glyph_paths": n_glyphs + numbers,
            "background_rectangles": "black, opacity 0.75, behind each equation and the title (Manim BackgroundRectangle)",
        },
        "animation": {
            "group_1_camera": "every group's matrix starts with the camera: zoom 1 -> 1.1 about the centre with a pan of (-70, +30) units, smoothstep eased",
            "group_2_field": "camera; opacity 0.45 -> 0.10 (draws only, not a layer group)",
            "group_3_equation": "camera * (Euler identity translates by (520, 260) and scales 1 -> 1.45 about its top-left)",
            "group_4_dot": "camera * dot moving along the blue curve from x = -6 to 6; also the group of the blurred glow layer",
            "group_5_square": "camera * rotation 0 -> 90 degrees",
            "group_6_fade": "camera; opacity 1 -> 0 (draws only)",
            "filtered_layers": "2 blur layers: glow under the moving dot (sigma 10), glow behind the animated equation (sigma 18)",
            "layer_group_opacity": "groups used by PUSH_LAYER nodes keep opacity 1 in every frame",
        },
        "typesetting": {"typst": crate::typst::version(), "math_font": "New Computer Modern Math (embedded in the Typst CLI)", "text_font": "New Computer Modern", "units": "typeset at the final size, 1 pt = 1 canvas unit; glyph outlines from Typst SVG export, imported with usvg 0.50"},
        "sources": [
            {"name": "procedural scene (this crate)", "licence": "generated"},
            {"name": "New Computer Modern / New Computer Modern Math glyph outlines via Typst 0.15.1", "licence": "GUST Font License 1.0 (NewCMMath, NewCM10 other than Regular); GPL-3.0+ with font exception (NewCM10-Regular)", "notice": "~/.local/share/palladion-spikes/s1-sources/typst-fonts/NOTICE-typst-assets-0.15.1.txt"},
        ],
        "dropped": {},
    }));
}
