//! `pld-vector`: this crate's operations on the command line, on SVG path data.
//!
//!     pld-vector union|intersect|subtract|xor [--evenodd] PATH PATH...
//!     pld-vector offset DISTANCE [--bevel|--miter LIMIT] [--evenodd] PATH
//!     pld-vector fillet RADIUS [--evenodd] PATH
//!
//! prints the result's path data on one line (an empty line for an empty shape). A negative distance
//! shrinks. `fillet` says on stderr which corners got a smaller radius.
use std::process::ExitCode;

use kurbo::BezPath;
use palladion_vector::shape::{FillRule, Join, Op, Region, combine, corners, fillet, offset};

const USAGE: &str = "usage: pld-vector union|intersect|subtract|xor [--evenodd] PATH PATH...
       pld-vector offset DISTANCE [--bevel|--miter LIMIT] [--evenodd] PATH
       pld-vector fillet RADIUS [--evenodd] PATH";

fn run(args: &[String]) -> Result<String, String> {
    let (name, rest) = args.split_first().ok_or(USAGE)?;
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
