//! What the integration tests share: the crate directory and the corpus tool, read when the test
//! runs. `cargo test` sets `CARGO_MANIFEST_DIR`, and a run of the stored test executables
//! (cmake/rust_prebuilt.py) sets both. A compile-time `env!` would name the checkout whose build
//! made the executable, which the machine's store shares with every checkout of the same content.

#![allow(dead_code)]

pub fn crate_dir() -> String {
    std::env::var("CARGO_MANIFEST_DIR").expect("run by cargo test or cmake/rust_prebuilt.py")
}

pub fn corpus_tool() -> std::ffi::OsString {
    std::env::var_os("PLD_BIN_EXE_PLD_TYPESET_CORPUS").unwrap_or_else(|| env!("CARGO_BIN_EXE_pld-typeset-corpus").into())
}
