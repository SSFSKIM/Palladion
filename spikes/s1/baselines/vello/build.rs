// Links the shared C++ support (exact Gaussian filters, downsample, pool, writers) that
// pdl_blend2d uses too, so both baselines pay for identical filter code.
fn main() {
    let common = "../common";
    println!("cargo:rerun-if-changed={common}/s1util.cpp");
    println!("cargo:rerun-if-changed={common}/s1util.h");
    cc::Build::new()
        .cpp(true)
        .std("c++20")
        .opt_level(3)
        .define("NDEBUG", None)
        .flag_if_supported(if cfg!(target_arch = "aarch64") { "-mcpu=native" } else { "-march=native" })
        .file(format!("{common}/s1util.cpp"))
        .compile("s1util");
    println!("cargo:rustc-link-lib=z");
}
