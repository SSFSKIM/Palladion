//! `pld-vector`: this crate's operations on the command line, on SVG path data.
//!
//!     pld-vector union|intersect|subtract|xor [--evenodd] PATH PATH...
//!
//! prints the result's path data on one line (an empty line for an empty shape).
use std::process::ExitCode;

use kurbo::BezPath;
use palladion_vector::shape::{FillRule, Op, Region, combine};

const USAGE: &str = "usage: pld-vector union|intersect|subtract|xor [--evenodd] PATH PATH...";

fn run(args: &[String]) -> Result<String, String> {
    let (name, rest) = args.split_first().ok_or(USAGE)?;
    let op = match name.as_str() {
        "union" => Op::Union,
        "intersect" => Op::Intersect,
        "subtract" => Op::Subtract,
        "xor" => Op::Xor,
        _ => return Err(USAGE.into()),
    };
    let rule = if rest.iter().any(|a| a == "--evenodd") { FillRule::EvenOdd } else { FillRule::NonZero };
    let operands = rest
        .iter()
        .filter(|a| *a != "--evenodd")
        .map(|d| BezPath::from_svg(d).map(|p| Region::new(p, rule)).map_err(|e| format!("{d:?}: {e}")))
        .collect::<Result<Vec<_>, _>>()?;
    combine(op, &operands).map(|s| s.path().to_svg()).map_err(|e| e.to_string())
}

fn main() -> ExitCode {
    let args: Vec<String> = std::env::args().skip(1).collect();
    match run(&args) {
        Ok(text) => {
            println!("{text}");
            ExitCode::SUCCESS
        }
        Err(e) => {
            eprintln!("pld-vector: {e}");
            ExitCode::FAILURE
        }
    }
}
