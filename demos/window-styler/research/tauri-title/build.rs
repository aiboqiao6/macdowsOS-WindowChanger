fn main() {
    // The fixture copies different scenarios to the same embedded page.
    for asset in ["check.js", "dom-title-layout.mjs", "index.html"] {
        println!("cargo:rerun-if-changed=../../out/tauri-title/page/{asset}");
    }
    tauri_build::build()
}
