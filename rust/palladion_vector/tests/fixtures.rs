//! The results the C++ curve library's test reads (cpp/curve/tests/shape_ops_test.cpp) are this crate's.
use kurbo::{BezPath, Shape as _};
use palladion_vector::shape::{FillRule, Join, Op, Region, Shape, combine, corners, fillet, offset};

const DISC: &str = "M1,0 C1,0.5522847498307936 0.5522847498307936,1 0,1 C-0.5522847498307936,1 -1,0.5522847498307936 -1,0 C-1,-0.5522847498307936 -0.5522847498307936,-1 0,-1 C0.5522847498307936,-1 1,-0.5522847498307936 1,0 Z";
const SMALL: &str = "M0.5,0 C0.5,0.2761423749153968 0.2761423749153968,0.5 0,0.5 C-0.2761423749153968,0.5 -0.5,0.2761423749153968 -0.5,0 C-0.5,-0.2761423749153968 -0.2761423749153968,-0.5 0,-0.5 C0.2761423749153968,-0.5 0.5,-0.2761423749153968 0.5,0 Z";
const BAR: &str = "M-2,-0.25 L2,-0.25 L2,0.25 L-2,0.25 Z";
const LEAF: &str = "M-1.5,-1 Q0,1.5 1.5,-1 Z";

#[test]
fn committed_results_are_current() {
    let mut text = String::from("# name, contours, area, path data; written by rust/palladion_vector/tests/fixtures.rs\n");
    let mut add = |name: &str, shape: &Shape| {
        let path = shape.path();
        text += &format!("{name}\t{}\t{}\t{}\n", shape.contours.len(), path.area(), path.to_svg());
    };
    for (name, op, operands) in [
        ("disc_and_bar", Op::Union, [DISC, BAR]),
        ("disc_cut_by_bar", Op::Subtract, [DISC, BAR]),
        ("ring", Op::Subtract, [DISC, SMALL]),
        ("lens", Op::Intersect, [DISC, LEAF]),
        ("odd", Op::Xor, [DISC, LEAF]),
    ] {
        let regions = operands.map(|d| Region::new(BezPath::from_svg(d).unwrap(), FillRule::NonZero));
        let shape = combine(op, &regions).unwrap();
        add(name, &shape);
        if name == "disc_and_bar" {
            add("grown", &offset(&shape.region(), 0.1, Join::Round).unwrap());
            add("filleted", &fillet(&shape, &vec![0.1; corners(&shape).len()]).unwrap().0);
        }
    }
    let file = "tests/fixtures/results.tsv"; // cargo runs a test in its package's directory
    if std::env::var_os("PLD_VECTOR_REWRITE").is_some() {
        std::fs::write(file, &text).unwrap();
    }
    assert_eq!(std::fs::read_to_string(file).unwrap_or_default(), text);
}
