//! `pld-vector`: this crate's operations on the command line, on SVG path data.
//!
//!     pld-vector union|intersect|subtract|xor [--evenodd] PATH PATH...
//!     pld-vector offset DISTANCE [--bevel|--miter LIMIT] [--evenodd] PATH
//!     pld-vector fillet RADIUS [--evenodd] PATH
//!
//!     pld-vector svg [--fonts DIR] [--write DIR] [--parts] [--lower] FILE|DIR...
//!     pld-vector package [--fonts DIR] [--fit] OUT FILE|DIR...
//!     pld-vector trace [--colors N|#RRGGBB,...] [--lines yes|no] [--tolerance PIXELS] [--ground #RRGGBB]
//!                      [--crop X,Y,W,H] [--labels FILE] [--part NAME=X,Y,W,H|NAME=#RRGGBB]... PICTURE OUT.svg
//!
//! prints the result's path data on one line (an empty line for an empty shape). A negative distance
//! shrinks. `fillet` says on stderr which corners got a smaller radius. `svg` prints a file as imported: its
//! tree, its definitions, and what the import didn't carry; `--write` puts it into DIR under its own name
//! too, as the plain SVG the import stands for. Of a directory it takes every .svg file below, written to
//! the same paths, and goes on past one that can't be read. With `--lower` it prints what the renderer's terms
//! can't say of a file and what they say otherwise, and writes the file in those terms alone, unless something
//! is refused. With `--parts` what the file hides is listed too; it is never written. `package` writes files into the directory OUT as scenes of one second, on white in a frame of 16 to 9,
//! for `pld-ir build`, and prints what isn't in them; with `--fit` the frame has the picture's own shape. `trace`
//! writes a picture as shapes.
use std::path::{Path, PathBuf};
use std::process::ExitCode;

use kurbo::BezPath;
use palladion_vector::shape::{FillRule, Join, Op, Region, combine, corners, fillet, offset};
use palladion_vector::svg::nodes::Stage;
use palladion_vector::svg::{Color, Fonts, import, import_parts};
use palladion_vector::trace::{self, Colors, Where};

const USAGE: &str = "usage: pld-vector union|intersect|subtract|xor [--evenodd] PATH PATH...
       pld-vector offset DISTANCE [--bevel|--miter LIMIT] [--evenodd] PATH
       pld-vector fillet RADIUS [--evenodd] PATH
       pld-vector svg [--fonts DIR] [--write DIR] [--parts] [--lower] FILE|DIR...
       pld-vector package [--fonts DIR] [--fit] OUT FILE|DIR...
       pld-vector trace [--colors N|#RRGGBB,...] [--lines yes|no] [--tolerance PIXELS] [--ground #RRGGBB]
                        [--crop X,Y,W,H] [--labels FILE] [--part NAME=X,Y,W,H|NAME=#RRGGBB]... PICTURE OUT.svg";

/// Every font file in a directory, in the order of their names.
fn fonts(dir: &str) -> Result<Fonts, String> {
    let entries = std::fs::read_dir(dir).map_err(|e| format!("{dir}: {e}"))?;
    let mut files: Vec<_> = entries.flatten().map(|e| e.path()).collect();
    files.retain(|f| f.extension().is_some_and(|e| e == "ttf" || e == "otf"));
    files.sort();
    let read = files.iter().map(|f| std::fs::read(f).map_err(|e| format!("{}: {e}", f.display())));
    Ok(Fonts::new(read.collect::<Result<Vec<_>, _>>()?))
}

fn svg(mut args: &[String]) -> Result<String, String> {
    let (mut with, mut write, mut lower, mut parts) = (Fonts::new([]), None, false, false);
    loop {
        args = match args {
            [flag, dir, rest @ ..] if flag == "--fonts" => {
                with = fonts(dir)?;
                rest
            }
            [flag, dir, rest @ ..] if flag == "--write" => {
                write = Some(Path::new(dir));
                rest
            }
            [flag, rest @ ..] if flag == "--lower" => {
                lower = true;
                rest
            }
            [flag, rest @ ..] if flag == "--parts" => {
                parts = true;
                rest
            }
            _ => break,
        };
    }
    if args.is_empty() {
        return Err(USAGE.into());
    }
    each(args, |file, name| {
        let data = std::fs::read(file).map_err(|e| format!("{}: {e}", file.display()))?;
        let import = if parts { import_parts(&data, &with) } else { import(&data, &with) };
        let import = import.map_err(|e| format!("{}: {e}", file.display()))?;
        let lowered = lower.then(|| import.document.lower());
        let (says, drawn) = match &lowered {
            Some(l) => (l.listing(&import.document), l.refused.is_empty()),
            None => (import.listing(), true),
        };
        if let Some(to) = write.filter(|_| drawn).map(|dir| dir.join(name)) {
            let text = lowered.map_or_else(|| import.document.to_svg(), |l| l.to_document().to_svg());
            put(&to, text.as_bytes())?;
        }
        Ok(format!("{}: {}", file.display(), says.trim_end()))
    })
}

fn package(mut args: &[String]) -> Result<String, String> {
    let (mut with, mut fit) = (Fonts::new([]), false);
    let (out, files) = loop {
        args = match args {
            [flag, dir, rest @ ..] if flag == "--fonts" => {
                with = fonts(dir)?;
                rest
            }
            [flag, rest @ ..] if flag == "--fit" => {
                fit = true;
                rest
            }
            [out, files @ ..] if !files.is_empty() => break (Path::new(out), files),
            _ => return Err(USAGE.into()),
        };
    };
    each(files, |file, name| {
        let data = std::fs::read(file).map_err(|e| format!("{}: {e}", file.display()))?;
        let import = import(&data, &with).map_err(|e| format!("{}: {e}", file.display()))?;
        let mut lowered = import.document.lower();
        let [w, h] = lowered.size;
        let frame = if fit { [8.0 * w / h, 8.0] } else { [8.0 * 16.0 / 9.0, 8.0] };
        let stage = Stage { frame, background: Color { r: 255, g: 255, b: 255 }, frames: 60, rate: 60 };
        let (package, more) = import.document.package(&lowered, &stage);
        lowered.refused.extend(more);
        put(&out.join(name).with_extension("wire"), &package)?;
        Ok(format!("{}: {}", file.display(), lowered.listing(&import.document).trim_end()))
    })
}

fn color(text: &str) -> Result<[u8; 3], String> {
    let v = text.strip_prefix('#').filter(|t| t.len() == 6).and_then(|t| u32::from_str_radix(t, 16).ok());
    v.map(|v| [(v >> 16) as u8, (v >> 8) as u8, v as u8]).ok_or_else(|| format!("{text:?} is no colour as #RRGGBB"))
}

fn traced(mut args: &[String]) -> Result<String, String> {
    let read = |file: &String| std::fs::read(file).map_err(|e| format!("{file}: {e}"));
    let mut options = trace::Options::default();
    let mut labels = None;
    while let [flag, value, rest @ ..] = args {
        match flag.as_str() {
            "--colors" if value.starts_with('#') => {
                options.colors = Colors::These(value.split(',').map(color).collect::<Result<_, _>>()?);
            }
            "--colors" => options.colors = Colors::Most(value.parse().map_err(|_| USAGE)?),
            "--lines" => options.lines = Some(value == "yes"),
            "--tolerance" => options.tolerance = value.parse().map_err(|_| USAGE)?,
            "--ground" => options.ground = Some(color(value)?),
            "--crop" => {
                let n: Result<Vec<u32>, _> = value.split(',').map(str::parse).collect();
                options.crop = Some(n.ok().and_then(|n| n.try_into().ok()).ok_or(USAGE)?);
            }
            "--labels" => labels = Some(read(value)?),
            "--part" => {
                let (name, at) = value.split_once('=').ok_or(USAGE)?;
                let at = if at.starts_with('#') {
                    Where::Color(color(at)?)
                } else {
                    let n: Result<Vec<f64>, _> = at.split(',').map(str::parse).collect();
                    Where::Box(n.ok().and_then(|n| n.try_into().ok()).ok_or(USAGE)?)
                };
                options.parts.push((name.to_string(), at));
            }
            _ => break,
        }
        args = rest;
    }
    let [picture, out] = args else { return Err(USAGE.into()) };
    options.labels = labels.as_deref();
    let svg = trace::trace(&read(picture)?, &options).map_err(|e| format!("{picture}: {e}"))?;
    put(Path::new(out), svg.as_bytes())?;
    let points = svg.matches(' ').count();
    Ok(format!("{out}: {} shapes, {} bytes, {points} words", svg.matches("<path").count(), svg.len()))
}

fn put(to: &Path, data: &[u8]) -> Result<(), String> {
    let made = std::fs::create_dir_all(to.parent().unwrap_or(to));
    made.and_then(|_| std::fs::write(to, data)).map_err(|e| format!("{}: {e}", to.display()))
}

/// What `one` says of each file, given its path and its name in the output; of a directory, of each .svg file below it,
/// past those it fails on.
fn each(args: &[String], one: impl Fn(&Path, &Path) -> Result<String, String>) -> Result<String, String> {
    let mut out = Vec::new();
    for arg in args.iter().map(Path::new) {
        if arg.is_dir() {
            for name in below(arg)? {
                out.push(one(&arg.join(&name), &name).unwrap_or_else(|e| e));
            }
        } else {
            out.push(one(arg, arg.file_name().unwrap_or_default().as_ref())?);
        }
    }
    Ok(out.join("\n"))
}

/// The .svg files below a directory, as paths from it, in order.
fn below(dir: &Path) -> Result<Vec<PathBuf>, String> {
    let (mut open, mut found) = (vec![dir.to_path_buf()], Vec::new());
    while let Some(d) = open.pop() {
        let entries = std::fs::read_dir(&d).map_err(|e| format!("{}: {e}", d.display()))?;
        for path in entries.flatten().map(|e| e.path()) {
            if path.is_dir() {
                open.push(path);
            } else if path.extension().is_some_and(|e| e == "svg") {
                found.extend(path.strip_prefix(dir).map(Path::to_path_buf));
            }
        }
    }
    found.sort();
    Ok(found)
}

fn run(args: &[String]) -> Result<String, String> {
    let (name, rest) = args.split_first().ok_or(USAGE)?;
    match name.as_str() {
        "svg" => return svg(rest),
        "package" => return package(rest),
        "trace" => return traced(rest),
        _ => {}
    }
    let mut rest = rest.iter();
    let number = |rest: &mut std::slice::Iter<String>| -> Result<f64, String> {
        rest.next().and_then(|v| v.parse().ok()).ok_or_else(|| USAGE.to_string())
    };
    let amount = if matches!(name.as_str(), "offset" | "fillet") { number(&mut rest)? } else { 0.0 };
    let (mut rule, mut join, mut paths) = (FillRule::NonZero, Join::Round, Vec::new());
    while let Some(a) = rest.next() {
        match a.as_str() {
            "--evenodd" => rule = FillRule::EvenOdd,
            "--bevel" => join = Join::Bevel,
            "--miter" => join = Join::Miter(number(&mut rest)?),
            d => paths.push(BezPath::from_svg(d).map_err(|e| format!("{d:?}: {e}"))?),
        }
    }
    let regions: Vec<Region> = paths.into_iter().map(|p| Region::new(p, rule)).collect();
    let boolean = |op| combine(op, &regions);
    let one = || if let [r] = &regions[..] { Ok(r) } else { Err(USAGE.to_string()) };
    let shape = match name.as_str() {
        "union" => boolean(Op::Union),
        "intersect" => boolean(Op::Intersect),
        "subtract" => boolean(Op::Subtract),
        "xor" => boolean(Op::Xor),
        "offset" => offset(one()?, amount, join),
        "fillet" => combine(Op::Union, std::slice::from_ref(one()?)).and_then(|s| {
            let at = corners(&s);
            let (shape, got) = fillet(&s, &vec![amount; at.len()])?;
            for (c, r) in at.iter().zip(got).filter(|(_, r)| *r < amount) {
                eprintln!("the corner at {} got {r}", c.at);
            }
            Ok(shape)
        }),
        _ => return Err(USAGE.into()),
    };
    shape.map(|s| s.path().to_svg()).map_err(|e| e.to_string())
}

fn main() -> ExitCode {
    let args: Vec<String> = std::env::args().skip(1).collect();
    match run(&args) {
        Ok(path) => {
            println!("{path}");
            ExitCode::SUCCESS
        }
        Err(e) => {
            eprintln!("pld-vector: {e}");
            ExitCode::FAILURE
        }
    }
}
