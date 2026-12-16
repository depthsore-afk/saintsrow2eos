use std::{env, fs, path::PathBuf};
fn main() {
    let runtime =
        PathBuf::from(env!("CARGO_MANIFEST_DIR")).join("../../apps/launcher/src-tauri/runtime");
    let out = PathBuf::from(env::var_os("OUT_DIR").unwrap());
    for file in ["SR2-EOS-LAN.asi", "loader.dll"] {
        let src = runtime.join(file);
        println!("cargo:rerun-if-changed={}", src.display());
        match fs::read(&src) {
            Ok(bytes) => fs::write(out.join(file), bytes).unwrap(),
            Err(_) if env::var_os("ULTOR_PACKAGE").is_none() => {
                fs::write(out.join(file), []).unwrap()
            }
            Err(_) => panic!("Missing native resource {file}"),
        }
    }
    println!("cargo:rerun-if-env-changed=ULTOR_PACKAGE");
}
