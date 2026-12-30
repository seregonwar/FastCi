use std::env;

fn main() {
    println!("cargo:rerun-if-env-changed=FASTCI_FFI_LIB_DIR");
    if let Ok(dir) = env::var("FASTCI_FFI_LIB_DIR") {
        let dir = dir.trim();
        if !dir.is_empty() {
            println!("cargo:rustc-link-search=native={dir}");
            if env::var("CARGO_CFG_TARGET_FAMILY").as_deref() == Ok("unix") {
                println!("cargo:rustc-link-arg-tests=-Wl,-rpath,{dir}");
            }
        }
    }
    println!("cargo:rustc-link-lib=dylib=fastci_ffi");
}
