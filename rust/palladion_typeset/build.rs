//! Finds the text faces the library embeds: Latin Modern Roman 10, which the dependency
//! install provides (deps.d/k3.lock pins GUST's archive by hash) and the repository never
//! holds. `tools/env` sets PALLADION_LATIN_MODERN to the unpacked archive; `src/world.rs`
//! includes each file through the variable named here.
use std::path::Path;

const FACES: &[(&str, &str)] = &[
    ("PLD_LMROMAN10_REGULAR", "lmroman10-regular.otf"),
    ("PLD_LMROMAN10_BOLD", "lmroman10-bold.otf"),
    ("PLD_LMROMAN10_ITALIC", "lmroman10-italic.otf"),
    ("PLD_LMROMAN10_BOLDITALIC", "lmroman10-bolditalic.otf"),
];

fn main() {
    println!("cargo:rerun-if-env-changed=PALLADION_LATIN_MODERN");
    let dir = std::env::var_os("PALLADION_LATIN_MODERN").unwrap_or_else(|| {
        panic!("PALLADION_LATIN_MODERN is not set: build inside tools/env after tools/bootstrap (deps.d/k3.lock provides Latin Modern)")
    });
    for (var, file) in FACES {
        let path = Path::new(&dir).join(file);
        assert!(path.is_file(), "{} is missing: re-run tools/bootstrap", path.display());
        println!("cargo:rerun-if-changed={}", path.display());
        println!("cargo:rustc-env={var}={}", path.display());
    }
}
