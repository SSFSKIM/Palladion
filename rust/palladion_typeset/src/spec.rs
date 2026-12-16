//! mitex's command specification, from the JSON committed beside the Typst scope it
//! describes (mitex-specs/regen_spec.py). Embedding the JSON instead of running
//! upstream's mitex-spec-gen keeps the build independent of a `typst` on PATH.
use std::sync::OnceLock;

use mitex_spec::{CommandSpec, JsonCommandSpec};

/// Shapes Palladion overrides: amsmath's extensible arrows take an optional label below
/// (`\xrightarrow[below]{above}`), which upstream's one-argument shape reads as the label.
/// The emitter writes these arrows itself, so only the argument shape matters.
pub(crate) const X_ARROWS: &[&str] = &[
    "xleftarrow", "xrightarrow", "xLeftarrow", "xRightarrow", "xleftrightarrow", "xLeftrightarrow",
    "xhookleftarrow", "xhookrightarrow", "xtwoheadleftarrow", "xtwoheadrightarrow", "xleftharpoonup",
    "xrightharpoonup", "xleftharpoondown", "xrightharpoondown", "xleftrightharpoons",
    "xrightleftharpoons", "xtofrom", "xmapsto", "xlongequal",
];

/// One argument, as the specification's JSON writes a command's shape.
fn one_arg() -> serde_json::Value {
    serde_json::json!({"kind": "right", "pattern": {"kind": "fixed-len", "len": 1}})
}

pub(crate) fn spec() -> &'static CommandSpec {
    static S: OnceLock<CommandSpec> = OnceLock::new();
    S.get_or_init(|| {
        let mut doc: serde_json::Value = serde_json::from_str(include_str!("../mitex-specs/default-spec.json"))
            .expect("the committed command specification parses");
        for name in X_ARROWS {
            doc["commands"][*name] = serde_json::json!({"kind": "glob-cmd", "pattern": "{,b}t", "alias": name});
        }
        // Text-mode commands upstream lacks or shapes for math only (`textmode`): the text
        // accents take the letter they accent (`\^` is upstream's argumentless hat).
        for name in crate::textmode::ACCENTS {
            let alias = doc["commands"][*name]["alias"].clone();
            doc["commands"][*name] = serde_json::json!({"kind": "cmd", "args": one_arg(), "alias": alias});
        }
        // LaTeX's paragraph boxes (`paragraph`): `\parbox[pos][height][inner]{width}{text}`,
        // `minipage` with the same options, and `\mbox`, an \hbox as `\text` is
        doc["commands"]["parbox"] = serde_json::json!({"kind": "glob-cmd", "pattern": "{,b}{,b}{,b}tt", "alias": "parbox"});
        doc["commands"]["minipage"] =
            serde_json::json!({"kind": "glob-env", "pattern": "{,b}{,b}{,b}t", "alias": "minipage", "ctx_feature": {"kind": "none"}});
        doc["commands"]["mbox"] = serde_json::json!({"kind": "cmd", "args": one_arg(), "alias": "#textmath"});
        for name in ["textsuperscript", "textsubscript"] {
            doc["commands"][name] = serde_json::json!({"kind": "cmd", "args": one_arg(), "alias": null});
        }
        let json: JsonCommandSpec = serde_json::from_value(doc).expect("the command specification is well formed");
        json.into()
    })
}

#[cfg(test)]
mod tests {
    /// A tree far deeper than the tree limit, asked for by a flat chain of attachments
    /// or reached through macro expansion from a short source, is refused on a small
    /// thread stack: it is never built, so nothing recurses along it.
    #[test]
    fn an_overdeep_tree_is_refused_without_recursing() {
        let by_macro = format!(
            r"\newcommand{{\a}}{{^b^b^b^b^b^b^b^b^b^b}}\newcommand{{\c}}{{\a\a\a\a\a\a\a\a\a\a}}\newcommand{{\d}}{{\c\c\c\c\c\c\c\c\c\c}}\newcommand{{\e}}{{\d\d\d\d\d\d\d\d\d\d}}x{}",
            r"\e".repeat(80)
        );
        assert!(by_macro.len() < 1024);
        for tex in [format!("x{}", "^b".repeat(80_000)), format!("x{}", "'".repeat(160_000)), by_macro] {
            let r = std::thread::Builder::new()
                .stack_size(1 << 20)
                .spawn(move || mitex_parser::parse_limited(&tex, super::spec().clone()).map(|_| ()))
                .unwrap()
                .join()
                .expect("no stack overflow");
            assert_eq!(r, Err(mitex_parser::ParseLimit::Depth));
        }
    }
}
