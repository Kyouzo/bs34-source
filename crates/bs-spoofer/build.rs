use std::path::PathBuf;

fn main() {
    let manifest = PathBuf::from(std::env::var("CARGO_MANIFEST_DIR").unwrap());
    let minhook = manifest.join("../../third_party/minhook-master");
    let src = minhook.join("src");

    cc::Build::new()
        .files([
            src.join("buffer.c"),
            src.join("hook.c"),
            src.join("trampoline.c"),
            src.join("hde/hde64.c"),
        ])
        .include(minhook.join("include"))
        .include(&src)
        .include(src.join("hde"))
        .define("WIN32_LEAN_AND_MEAN", None)
        .define("NOMINMAX", None)
        .static_crt(true)
        .flag("/GS-")
        .warnings(false)
        .compile("minhook");

    // Manual-mapped image: the loader does not run CRT startup code, so the
    // entry point is the DLL export itself. Scoped to cdylib: the test harness
    // needs its own entry and its own runtime.
    println!("cargo:rustc-link-arg-cdylib=/ENTRY:DllMain");

    for path in [
        src.join("buffer.c"),
        src.join("hook.c"),
        src.join("trampoline.c"),
        src.join("hde/hde64.c"),
    ] {
        println!("cargo:rerun-if-changed={}", path.display());
    }
}
