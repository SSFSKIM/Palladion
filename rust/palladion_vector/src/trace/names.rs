//! What a colour is called.
use std::collections::HashMap;

use super::field::{Lab, dist, lab};

const NAMES: [(&str, [u8; 3]); 45] = [
    ("black", [16, 16, 18]),
    ("charcoal", [58, 54, 54]),
    ("gray", [128, 128, 128]),
    ("silver", [190, 190, 194]),
    ("white", [255, 255, 255]),
    ("cream", [246, 232, 200]),
    ("beige", [222, 196, 156]),
    ("tan", [196, 154, 108]),
    ("taupe", [140, 122, 104]),
    ("brown", [130, 78, 44]),
    ("umber", [84, 56, 40]),
    ("maroon", [104, 22, 34]),
    ("red", [214, 32, 32]),
    ("crimson", [168, 24, 52]),
    ("rust", [176, 74, 34]),
    ("coral", [242, 120, 98]),
    ("salmon", [244, 168, 146]),
    ("orange", [244, 136, 32]),
    ("copper", [206, 120, 70]),
    ("ochre", [204, 144, 60]),
    ("gold", [222, 170, 48]),
    ("yellow", [250, 222, 50]),
    ("lemon", [252, 244, 150]),
    ("olive", [120, 120, 44]),
    ("lime", [150, 220, 50]),
    ("green", [44, 160, 62]),
    ("forest", [28, 84, 44]),
    ("sage", [150, 176, 140]),
    ("mint", [174, 236, 200]),
    ("teal", [20, 128, 128]),
    ("cyan", [50, 214, 232]),
    ("sky", [140, 200, 240]),
    ("azure", [40, 130, 230]),
    ("blue", [32, 60, 220]),
    ("navy", [22, 28, 90]),
    ("steel", [90, 120, 150]),
    ("slate", [70, 82, 98]),
    ("indigo", [66, 44, 148]),
    ("purple", [130, 50, 170]),
    ("lavender", [196, 176, 234]),
    ("plum", [104, 44, 92]),
    ("mauve", [160, 130, 146]),
    ("magenta", [222, 44, 190]),
    ("pink", [250, 170, 200]),
    ("rose", [226, 84, 128]),
];

/// Names already given: a second brown is `brown2`.
#[derive(Default)]
pub struct Names(HashMap<String, usize>);

impl Names {
    pub fn of(&mut self, color: Lab) -> String {
        self.free(nearest(color).to_string())
    }

    /// A line's class: `line-brown`.
    pub fn line(&mut self, color: Lab) -> String {
        self.free(format!("line-{}", nearest(color)))
    }

    fn free(&mut self, name: String) -> String {
        let n = self.0.entry(name.clone()).or_default();
        *n += 1;
        if *n > 1 { format!("{name}{n}") } else { name }
    }
}

fn nearest(color: Lab) -> &'static str {
    NAMES.iter().min_by(|a, b| dist(lab(a.1), color).total_cmp(&dist(lab(b.1), color))).expect("names").0
}
