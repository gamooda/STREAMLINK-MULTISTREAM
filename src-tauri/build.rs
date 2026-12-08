fn main() {
    println!("cargo:rerun-if-changed=icons/icon.ico");
    tauri_build::build();
    if std::env::var("CARGO_CFG_TARGET_OS").map(|os| os == "windows").unwrap_or(false) {
        let mut resource = winresource::WindowsResource::new();
        resource
            .set_icon("icons/icon.ico")
            .set("FileDescription", "Streamlink Multistream")
            .set("ProductName", "Streamlink Multistream")
            .set("OriginalFilename", "StreamlinkMultistream.exe");
        resource.compile().expect("Windows application resources could not be compiled");
    }
}
