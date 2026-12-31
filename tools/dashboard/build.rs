//! Embeds the FastCi icon and version metadata into the Windows executable so
//! the taskbar, title bar and Explorer show the application icon.

fn main() {
    println!("cargo:rerun-if-changed=../../assets/logo.ico");

    #[cfg(windows)]
    {
        let icon = std::path::Path::new(env!("CARGO_MANIFEST_DIR")).join("../../assets/logo.ico");
        let mut resource = winresource::WindowsResource::new();
        resource.set_icon(icon.to_str().expect("icon path is valid UTF-8"));
        resource.set("ProductName", "FastCi Dashboard");
        resource.set("FileDescription", "FastCi Dashboard");
        resource.set("CompanyName", "FastCi");
        resource.set("LegalCopyright", "GPL-3.0-only");
        if let Err(error) = resource.compile() {
            panic!("failed to embed Windows resources: {error}");
        }
    }
}
