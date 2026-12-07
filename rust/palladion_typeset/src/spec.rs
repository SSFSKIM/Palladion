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

pub(crate) fn spec() -> &'static CommandSpec {
    static S: OnceLock<CommandSpec> = OnceLock::new();
    S.get_or_init(|| {
        let mut doc: serde_json::Value = serde_json::from_str(include_str!("../mitex-specs/default-spec.json"))
            .expect("the committed command specification parses");
        for name in X_ARROWS {
            doc["commands"][*name] = serde_json::json!({"kind": "glob-cmd", "pattern": "{,b}t", "alias": name});
        }
        let json: JsonCommandSpec = serde_json::from_value(doc).expect("the command specification is well formed");
        json.into()
    })
}
