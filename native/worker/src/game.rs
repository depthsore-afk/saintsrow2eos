use crate::{hash, wide};
use std::{
    fs,
    io::{Read, Seek, SeekFrom, Write},
    os::windows::fs::MetadataExt,
    path::{Path, PathBuf},
};
use windows_sys::{
    core::w,
    Win32::{
        Foundation::*,
        System::{
            Diagnostics::ToolHelp::*,
            WindowsProgramming::{GetPrivateProfileIntW, WritePrivateProfileStringW},
        },
    },
};
use winreg::{enums::*, RegKey};
pub const HOOK: &[u8] = include_bytes!(concat!(env!("OUT_DIR"), "/SR2-EOS-LAN.asi"));
const LOADER: &[u8] = include_bytes!(concat!(env!("OUT_DIR"), "/loader.dll"));
const ASI: &str = r"scripts\SR2-EOS-LAN.asi";
const OLD: [&str; 2] = [
    "0bc28809626c1e7adfb55b5744d3d96bc22fa6d3a5915015ed642c2d229c6dce",
    "3da51213703e1a7a7c2bf080d0263a8c27f0d548830fb0015a79edf7c1a5f7f0",
];

pub fn valid(exe: &Path) -> bool {
    if !exe.is_absolute()
        || !exe
            .file_name()
            .is_some_and(|s| s.eq_ignore_ascii_case("SR2_pc.exe"))
    {
        return false;
    }
    let Ok(mut f) = fs::File::open(exe) else {
        return false;
    };
    let mut dos = [0; 64];
    let mut pe = [0; 24];
    f.read_exact(&mut dos).is_ok()
        && &dos[..2] == b"MZ"
        && f.seek(SeekFrom::Start(
            u32::from_le_bytes(dos[60..].try_into().unwrap()) as u64,
        ))
        .is_ok()
        && f.read_exact(&mut pe).is_ok()
        && pe[..6] == *b"PE\0\0\x4c\x01"
        && u16::from_le_bytes([pe[22], pe[23]]) & 0x2002 == 2
}
fn libraries(vdf: &str) -> Vec<PathBuf> {
    vdf.lines()
        .filter_map(|line| {
            let mut fields = line.split('"');
            let key = fields.nth(1)?;
            let val = fields.nth(1)?;
            if key.eq_ignore_ascii_case("path") || key.parse::<u32>().is_ok() {
                let p = PathBuf::from(val.replace(r"\\", r"\"));
                if p.is_absolute() {
                    return Some(p);
                }
            }
            None
        })
        .collect()
}
pub fn detect(saved: Option<PathBuf>) -> Option<PathBuf> {
    if let Some(p) = saved.filter(|x| valid(x)) {
        return Some(p);
    }
    let mut roots = vec![];
    let mut games = vec![];
    for hive in [HKEY_CURRENT_USER, HKEY_LOCAL_MACHINE] {
        for view in [KEY_WOW64_32KEY, KEY_WOW64_64KEY] {
            let read = |key: &str, name: &str| {
                RegKey::predef(hive)
                    .open_subkey_with_flags(key, KEY_READ | view)
                    .ok()?
                    .get_value::<String, _>(name)
                    .ok()
                    .map(PathBuf::from)
            };
            for value in ["InstallPath", "SteamPath"] {
                roots.extend(read(r"SOFTWARE\Valve\Steam", value))
            }
            games.extend(read(r"SOFTWARE\GOG.com\Games\1430740458", "path"));
            for app in ["Steam App 9480", "1430740458_is1"] {
                games.extend(read(
                    &format!(r"SOFTWARE\Microsoft\Windows\CurrentVersion\Uninstall\{app}"),
                    "InstallLocation",
                ));
            }
        }
    }
    for var in ["ProgramFiles", "ProgramFiles(x86)"] {
        if let Some(p) = std::env::var_os(var).map(PathBuf::from) {
            roots.push(p.join("Steam"));
            games.push(p.join(r"GOG Galaxy\Games\Saints Row 2"));
        }
    }
    for root in roots.clone() {
        if let Ok(text) = fs::read_to_string(root.join(r"steamapps\libraryfolders.vdf")) {
            roots.extend(libraries(&text))
        }
    }
    for letter in 'C'..='Z' {
        let path = PathBuf::from(format!(r"{letter}:\"));
        if unsafe { windows_sys::Win32::Storage::FileSystem::GetDriveTypeW(wide(&path).as_ptr()) }
            != 3
        {
            continue;
        }
        roots.push(path.join("SteamLibrary"));
        for sub in [
            r"GOG Games\Saints Row 2",
            r"Games\Saints Row 2",
            r"Program Files\GOG Galaxy\Games\Saints Row 2",
            r"Program Files (x86)\GOG Galaxy\Games\Saints Row 2",
        ] {
            games.push(path.join(sub))
        }
    }
    games.extend(
        roots
            .into_iter()
            .map(|p| p.join(r"steamapps\common\Saints Row 2")),
    );
    games
        .into_iter()
        .map(|p| p.join("SR2_pc.exe"))
        .find(|p| valid(p))
}
fn equal(file: &Path, bytes: &[u8]) -> bool {
    !bytes.is_empty()
        && fs::metadata(file).is_ok_and(|m| m.len() == bytes.len() as u64)
        && fs::read(file).is_ok_and(|data| data == bytes)
}
fn recognized(hook: &Path, receipt: &Path) -> bool {
    fs::metadata(hook).is_ok_and(|m| m.len() < 1048576)
        && fs::read(hook).is_ok_and(|v| {
            let digest = hash(&v);
            OLD.contains(&digest.as_str()) || equal(receipt, digest.as_bytes())
        })
}
pub fn removable(exe: &Path) -> bool {
    exe.parent().is_some_and(|p| {
        installed(exe) || recognized(&p.join(ASI), &p.join(r"scripts\SR2-EOS-LAN.ultor-sha256"))
    })
}
pub fn installed(exe: &Path) -> bool {
    exe.parent().is_some_and(|p| equal(&p.join(ASI), HOOK))
}
pub fn needs_binding(exe: &Path) -> bool {
    let Some(dir) = exe.parent() else {
        return false;
    };
    let p = dir.join("juiced.ini");
    p.is_file()
        && unsafe {
            GetPrivateProfileIntW(
                w!("Multiplayer"),
                w!("FixNetworkBinding"),
                0,
                wide(p).as_ptr(),
            )
        } != 1
}
fn text(data: &[u16]) -> String {
    String::from_utf16_lossy(&data[..data.iter().position(|&v| v == 0).unwrap_or(data.len())])
}
pub fn running() -> (bool, bool) {
    unsafe {
        let snap = CreateToolhelp32Snapshot(TH32CS_SNAPPROCESS, 0);
        if snap == INVALID_HANDLE_VALUE {
            return (false, false);
        }
        let mut proc: PROCESSENTRY32W = std::mem::zeroed();
        proc.dwSize = std::mem::size_of_val(&proc) as u32;
        let mut ok = Process32FirstW(snap, &mut proc);
        let mut pid = 0;
        while ok != 0 {
            if text(&proc.szExeFile).eq_ignore_ascii_case("SR2_pc.exe") {
                pid = proc.th32ProcessID;
                break;
            }
            ok = Process32NextW(snap, &mut proc);
        }
        CloseHandle(snap);
        if pid == 0 {
            return (false, false);
        }
        let modules = CreateToolhelp32Snapshot(TH32CS_SNAPMODULE32 | TH32CS_SNAPMODULE, pid);
        if modules == INVALID_HANDLE_VALUE {
            return (true, false);
        }
        let mut m: MODULEENTRY32W = std::mem::zeroed();
        m.dwSize = std::mem::size_of_val(&m) as u32;
        let mut loaded = false;
        let mut ok = Module32FirstW(modules, &mut m);
        while ok != 0 {
            if text(&m.szModule).eq_ignore_ascii_case("SR2-EOS-LAN.asi") {
                loaded = true;
                break;
            }
            ok = Module32NextW(modules, &mut m);
        }
        CloseHandle(modules);
        (true, loaded)
    }
}
fn plain(p: &Path) -> bool {
    match fs::symlink_metadata(p) {
        Ok(m) => m.file_attributes() & 0x400 == 0,
        Err(e) => e.kind() == std::io::ErrorKind::NotFound,
    }
}
fn write(p: &Path, data: &[u8], replace: bool) -> std::io::Result<()> {
    let mut tmp = tempfile::NamedTempFile::new_in(p.parent().unwrap())?;
    tmp.write_all(data)?;
    tmp.as_file().sync_all()?;
    if replace {
        tmp.persist(p)?;
    } else {
        tmp.persist_noclobber(p)?;
    }
    Ok(())
}
pub fn deploy(exe: &Path, remove: bool, binding: bool) -> Result<(), String> {
    if !valid(exe) || HOOK.is_empty() || LOADER.is_empty() {
        return Err("game".into());
    }
    if running().0 {
        return Err("running".into());
    }
    let dir = exe.parent().ok_or("game")?;
    let scripts = dir.join("scripts");
    let hook = dir.join(ASI);
    let receipt = scripts.join("SR2-EOS-LAN.ultor-sha256");
    let backup = scripts.join("SR2-EOS-LAN.asi.ultor-backup");
    let loader = dir.join("d3d9.dll");
    let mark = dir.join("UltorRelay-loader.txt");
    let ini = dir.join("juiced.ini");
    if !exe
        .to_string_lossy()
        .as_bytes()
        .get(1)
        .is_some_and(|v| *v == b':')
        || exe.ancestors().any(|p| !plain(p))
        || [&scripts, &hook, &receipt, &backup, &loader, &mark, &ini]
            .iter()
            .any(|p| !plain(p))
    {
        return Err("path".into());
    }
    let io = |_: std::io::Error| "install".to_string();
    let known = |p: &Path| {
        fs::metadata(p).is_ok_and(|m| m.len() < 1048576)
            && fs::read(p).is_ok_and(|v| OLD.contains(&hash(&v).as_str()))
    };
    // Recognize previous builds by their installation receipt, never by filename alone.
    let ours = fs::metadata(&hook).is_ok_and(|m| m.len() < 1048576)
        && fs::read(&hook).is_ok_and(|v| equal(&receipt, hash(&v).as_bytes()));
    if receipt.exists() && !ours && !equal(&hook, HOOK) && !equal(&receipt, hash(HOOK).as_bytes()) {
        return Err("foreign".into());
    }
    if remove {
        if equal(&hook, HOOK) || ours || known(&hook) {
            fs::remove_file(&hook).map_err(io)?;
        } else if hook.exists() {
            return Err("foreign".into());
        }
        if receipt.exists() {
            fs::remove_file(&receipt).map_err(io)?;
        }
        if equal(&mark, b"Ultor Relay v1") && equal(&loader, LOADER) {
            fs::remove_file(loader).map_err(io)?;
            fs::remove_file(mark).map_err(io)?;
        }
        return Ok(());
    }
    fs::create_dir_all(&scripts).map_err(io)?;
    if !equal(&hook, HOOK) {
        let existing = hook.exists();
        if existing {
            if !ours && !known(&hook) {
                return Err("foreign".into());
            }
            if !ours && !backup.exists() {
                write(&backup, &fs::read(&hook).map_err(io)?, false).map_err(io)?;
            }
        }
        write(&hook, HOOK, existing).map_err(io)?;
    }
    if !equal(&receipt, hash(HOOK).as_bytes()) {
        write(&receipt, hash(HOOK).as_bytes(), receipt.exists()).map_err(io)?;
    }
    if ![
        "d3d9.dll",
        "dinput8.dll",
        "dsound.dll",
        "winmm.dll",
        "version.dll",
    ]
    .iter()
    .any(|file| dir.join(file).exists())
        && !mark.exists()
    {
        write(&loader, LOADER, false).map_err(io)?;
        if write(&mark, b"Ultor Relay v1", false).is_err() {
            let _ = fs::remove_file(&loader);
            return Err("install".into());
        }
    }
    if binding && needs_binding(exe) {
        let bak = dir.join("juiced.ini.ultor-backup");
        if !plain(&bak) || fs::metadata(&ini).map_err(io)?.len() > 2097152 {
            return Err("path".into());
        }
        let data = fs::read(&ini).map_err(io)?;
        if !bak.exists() {
            write(&bak, &data, false).map_err(io)?
        }
        let tmp = tempfile::Builder::new()
            .suffix(".ini")
            .tempfile_in(dir)
            .map_err(io)?;
        fs::write(tmp.path(), data).map_err(io)?;
        if unsafe {
            WritePrivateProfileStringW(
                w!("Multiplayer"),
                w!("FixNetworkBinding"),
                w!("1"),
                wide(tmp.path()).as_ptr(),
            )
        } == 0
        {
            return Err("binding".into());
        }
        tmp.persist(ini).map_err(|_| "binding")?;
    }
    Ok(())
}
#[cfg(test)]
mod tests {
    use super::*;
    #[test]
    fn parse_vdf() {
        assert_eq!(
            libraries(
                r#""path" "D:\\Games Folder"
    "1" "E:\\SteamLibrary"
    "label" "skip""#
            ),
            [
                PathBuf::from(r"D:\Games Folder"),
                PathBuf::from(r"E:\SteamLibrary")
            ]
        )
    }

    #[test]
    fn upgrade_preserves_graphics_and_foreign_mods() {
        if HOOK.is_empty() || LOADER.is_empty() {
            return;
        }
        let dir = tempfile::tempdir().unwrap();
        let p = dir.path();
        let mut image = [0u8; 88];
        image[..2].copy_from_slice(b"MZ");
        image[60] = 64;
        image[64..70].copy_from_slice(b"PE\0\0\x4c\x01");
        let exe = p.join("SR2_pc.exe");
        fs::write(&exe, image).unwrap();
        assert!(!valid(&exe));
        image[86] = 2;
        fs::write(&exe, image).unwrap();
        let ini = p.join("juiced.ini");
        let original = b"[Multiplayer]\r\nFixNetworkBinding=0\r\nOther=42\r\n";
        fs::write(&ini, original).unwrap();
        let dxvk = p.join("d3d9.dll");
        fs::write(&dxvk, b"dxvk").unwrap();
        deploy(&exe, false, false).unwrap();
        assert!(installed(&exe) && needs_binding(&exe));
        assert!(equal(&ini, original));
        let hook = p.join(ASI);
        fs::write(&hook, b"previous").unwrap();
        assert!(!removable(&exe));
        assert_eq!(deploy(&exe, false, false).unwrap_err(), "foreign");
        assert_eq!(deploy(&exe, true, false).unwrap_err(), "foreign");
        assert!(equal(&hook, b"previous"));
        fs::write(
            p.join(r"scripts\SR2-EOS-LAN.ultor-sha256"),
            hash(b"previous"),
        )
        .unwrap();
        deploy(&exe, false, true).unwrap();
        assert!(installed(&exe) && !needs_binding(&exe));
        assert!(equal(&p.join("juiced.ini.ultor-backup"), original));
        assert!(fs::read_to_string(&ini).unwrap().contains("Other=42"));
        deploy(&exe, true, false).unwrap();
        assert!(!hook.exists() && equal(&dxvk, b"dxvk"));
        fs::remove_file(&dxvk).unwrap();
        deploy(&exe, false, false).unwrap();
        assert!(equal(&dxvk, LOADER));
        deploy(&exe, true, false).unwrap();
        assert!(!dxvk.exists());
    }
}
