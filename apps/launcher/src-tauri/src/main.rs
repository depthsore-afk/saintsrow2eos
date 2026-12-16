#![cfg_attr(not(debug_assertions), windows_subsystem = "windows")]

use serde::Serialize;
use std::{
    fs,
    io::{BufRead, BufReader, Read, Write},
    os::windows::process::CommandExt,
    path::{Path, PathBuf},
    process::{Child, Command, Stdio},
    sync::{mpsc, Arc, Mutex},
    thread,
    time::{Duration, Instant},
};
use tauri::{Manager, State};
use ultor_worker::{code, game, random_code, Request};

#[derive(Clone, Default, Serialize)]
struct Status {
    configured: bool,
    code: String,
    phase: String,
    mode: String,
    detail: String,
    route: String,
    rtt: Option<u32>,
    room: String,
    game: String,
    installed: bool,
    running: bool,
    loaded: bool,
    binding: bool,
    firewall: String,
    eos: bool,
    packets: [u64; 3],
    lan: String,
    custom: bool,
    launched: bool,
}
struct Session {
    child: Child,
    stop_deadline: Option<Instant>,
    lines: mpsc::Receiver<(bool, String)>,
    deadline: Instant,
    timed_out: bool,
    pending: Option<tempfile::TempDir>,
    importing: bool,
    identity: Option<String>,
    failure: Option<String>,
}
impl Session {
    fn new(child: Child, lines: mpsc::Receiver<(bool, String)>) -> Self {
        Self {
            child,
            lines,
            stop_deadline: None,
            pending: None,
            importing: false,
            deadline: Instant::now() + Duration::from_secs(120),
            timed_out: false,
            identity: None,
            failure: None,
        }
    }

    fn finish_import(&self) -> Result<(), String> {
        if !self.importing {
            return Ok(());
        }
        if let Some(dir) = self.pending.as_ref() {
            let path = dir.path();
            let parent = path.parent().ok_or("Не найдена папка настроек")?;
            fs::rename(path.join("eos.ini"), parent.join("eos.ini"))
                .map_err(|e| format!("Не удалось сохранить настройки EOS: {e}"))?;
        }
        Ok(())
    }
}
#[derive(Default)]
struct Bridge {
    status: Status,
    session: Option<Session>,
    invite: String,
    autoplay: bool,
    next_scan: Option<Instant>,
}
type AppState<'a> = State<'a, Arc<Mutex<Bridge>>>;

fn runtime() -> Result<PathBuf, String> {
    let path = std::env::current_exe().map_err(|e| e.to_string())?;
    Ok(path
        .parent()
        .ok_or("Не найдена папка приложения")?
        .join("runtime"))
}

fn player_code(value: &str) -> bool {
    value.len() == 32 && value.bytes().all(|b| b.is_ascii_hexdigit())
}

fn data_dir() -> Result<PathBuf, String> {
    let dir = PathBuf::from(std::env::var_os("LOCALAPPDATA").ok_or("profile")?).join("Ultor Relay");
    fs::create_dir_all(&dir).map_err(|_| "profile")?;
    Ok(dir)
}
const EMBEDDED: [Option<&str>; 5] = [
    option_env!("EOS_PRODUCT_ID"),
    option_env!("EOS_SANDBOX_ID"),
    option_env!("EOS_DEPLOYMENT_ID"),
    option_env!("EOS_CLIENT_ID"),
    option_env!("EOS_CLIENT_SECRET"),
];

fn overrides() -> Result<PathBuf, String> {
    let path = data_dir()?.join("developer");
    fs::create_dir_all(&path).map_err(|_| "profile")?;
    Ok(path)
}

fn credentials(import: Option<&str>) -> Result<Vec<String>, String> {
    let custom = data_dir()?.join("developer").join("eos.ini");
    if import.is_none()
        && !custom.is_file()
        && EMBEDDED.iter().all(|v| v.is_some_and(|s| !s.is_empty()))
    {
        return Ok(EMBEDDED.iter().flatten().map(|s| s.to_string()).collect());
    }
    let data = match import {
        Some(v) => v.to_owned(),
        None => {
            let path = if custom.is_file() {
                custom
            } else {
                runtime()?.join("eos.ini")
            };
            normalize_settings(&read_settings(&path).map_err(|_| "config")?).ok_or("config")?
        }
    };
    Ok(data
        .lines()
        .filter_map(|line| line.split_once('=').map(|(_, v)| v.to_owned()))
        .collect())
}
fn launch(status: &mut Status) -> Result<(), String> {
    let path = PathBuf::from(&status.game);
    if !game::valid(&path) || !game::installed(&path) {
        return Err("game".into());
    }
    if game::running().0 {
        return Err("running".into());
    }
    Command::new(&path)
        .current_dir(path.parent().unwrap())
        .spawn()
        .map_err(|_| "launch")?;
    status.launched = true;
    Ok(())
}
impl Bridge {
    fn refresh_game(&mut self) {
        let path = PathBuf::from(&self.status.game);
        self.status.installed = game::removable(&path);
        self.status.binding = game::needs_binding(&path);
        (self.status.running, self.status.loaded) = game::running();
        self.next_scan = Some(Instant::now() + Duration::from_secs(2));
    }

    fn disconnect(&mut self) {
        if let Some(session) = self.session.as_mut() {
            session.child.stdin.take();
            session
                .stop_deadline
                .get_or_insert_with(|| Instant::now() + Duration::from_secs(3));
            self.status.phase = "stopping".into();
            self.status.route.clear();
            self.status.rtt = None;
            self.status.detail.clear();
        }
    }

    fn update(&mut self) {
        let Some(session) = self.session.as_mut() else {
            return;
        };
        let mut drained = false;
        for _ in 0..128 {
            let (stderr, line) = match session.lines.try_recv() {
                Ok(line) => line,
                Err(mpsc::TryRecvError::Disconnected) => {
                    drained = true;
                    break;
                }
                Err(mpsc::TryRecvError::Empty) => break,
            };
            if session.stop_deadline.is_some() {
                continue;
            }
            if stderr || line.starts_with("Error ") {
                let msg = line.strip_prefix("Error ").unwrap_or(&line);
                let safe = match msg {
                    "game" | "busy" | "install" | "runtime" | "elevation" | "missing"
                    | "expired" | "lobby" | "adapter" | "role" | "running" | "foreign" | "path"
                    | "binding" | "collision" | "invite" | "closed" | "ipc" | "config" => msg,
                    _ => "eos",
                };
                session.failure.get_or_insert_with(|| safe.into());
            } else if line == "Hook installed" {
                self.status.installed = true;
            } else if line == "Room ready" {
                self.status.room = self.invite.clone();
                self.status.phase = "waiting".into();
            } else if line == "Room waiting" {
                session.deadline = Instant::now() + Duration::from_secs(60);
                self.status.phase = "waiting".into();
            } else if let Some(v) = line.strip_prefix("Firewall ") {
                self.status.firewall = v.to_string();
            } else if let Some(v) = line.strip_prefix("LAN ") {
                self.status.lan = v.to_string();
            } else if let Some(code) = line
                .strip_prefix("Your player ID: ")
                .filter(|code| player_code(code))
            {
                self.status.eos = true;
                let code = code.to_ascii_lowercase();
                if self.status.mode != "id" {
                    self.status.code = code.clone();
                }
                session.identity = Some(code);
            } else if line.starts_with("Peer connected.") {
                self.status.room.clear();
                self.status.phase = "connected".into();
                self.status.detail.clear();
                if self.autoplay && !self.status.launched {
                    self.autoplay = false;
                    if let Err(e) = launch(&mut self.status) {
                        self.status.detail = e;
                    }
                }
            } else if let Some(route @ ("direct" | "relay")) = line.strip_prefix("Route: ") {
                if self.status.route != route {
                    self.status.rtt = None;
                }
                self.status.route = route.into();
            } else if let Some(value) = line.strip_prefix("RTT ") {
                if self.status.phase == "connected" {
                    self.status.rtt = value.parse::<u32>().ok().filter(|v| *v < 2000);
                }
            } else if line.starts_with("Lost peer")
                || line.starts_with("EOS peer closed")
                || line.starts_with("Refreshing peer")
            {
                self.status.phase = "waiting".into();
                self.status.route.clear();
                self.status.rtt = None;
                self.status.lan.clear();
                self.status.detail = "recover".into();
            } else if line.starts_with("SR2 EOS adapter:") {
                self.status.room.clear();
                self.status.phase = "waiting".into();
            }
            // Only regular bridge health reports extend the watchdog during gameplay.
            if line.starts_with("Connected | LAN packets")
                || line.starts_with("Waiting for friend | LAN packets")
            {
                let n: Vec<u64> = line
                    .split(|c: char| !c.is_ascii_digit())
                    .filter_map(|v| v.parse().ok())
                    .collect();
                if let Ok(values) = n.try_into() {
                    self.status.packets = values
                }
                session.deadline = Instant::now() + Duration::from_secs(45);
            }
        }
        let now = Instant::now();
        if session.stop_deadline.is_none() && now >= session.deadline {
            session.timed_out = true;
            self.disconnect();
            return;
        }
        let forced = session
            .stop_deadline
            .is_some_and(|deadline| now >= deadline);
        let exit = match session.child.try_wait() {
            Ok(Some(exit)) if drained || forced => exit,
            Ok(None) if forced => {
                if session.child.kill().is_err() {
                    self.status.detail = "Не удалось завершить мост. Повторяем попытку…".into();
                }
                return;
            }
            Err(e) => {
                session.failure = Some(format!("Ошибка состояния сетевого моста: {e}"));
                session.timed_out = true;
                if forced {
                    let _ = session.child.kill();
                } else {
                    self.disconnect();
                }
                return;
            }
            _ => return,
        };
        let session = self.session.take().unwrap();
        self.status.route.clear();
        self.status.rtt = None;
        self.status.detail.clear();
        self.status.firewall.clear();
        self.status.room.clear();
        self.status.eos = false;
        self.status.lan.clear();
        self.next_scan = None;
        let result = if session.timed_out {
            Err(session.failure.unwrap_or_else(|| "timeout".into()))
        } else if session.stop_deadline.is_some()
            || (exit.success() && self.status.mode == "remove")
        {
            Ok(())
        } else if exit.success() && self.status.mode == "id" && session.identity.is_some() {
            session
                .finish_import()
                .map(|()| self.status.code = session.identity.unwrap())
        } else {
            Err(session.failure.unwrap_or_else(|| "closed".into()))
        };
        self.status.phase = match result {
            Ok(()) => "idle",
            Err(message) => {
                self.status.detail = message;
                "error"
            }
        }
        .into();
    }

    fn start(
        &mut self,
        role: &str,
        friend: &str,
        import: Option<String>,
        binding: bool,
        autoplay: bool,
    ) -> Result<(), String> {
        self.update();
        if self.session.is_some() {
            return Err("busy".into());
        }
        let folder = runtime()?;
        let importing = import.is_some();
        let values = if role == "remove" {
            vec![]
        } else {
            credentials(import.as_deref())?
        };
        let pending = if let Some(data) = import {
            Some(stage_settings(&overrides()?, &data)?)
        } else {
            None
        };
        let mut command;
        let payload;
        let invite = match role {
            "create" => random_code()?,
            "enter" => code(friend).ok_or("invite")?,
            "host" | "join" if friend.eq_ignore_ascii_case(&self.status.code) => {
                return Err("invite".into())
            }
            _ => friend.into(),
        };
        if role == "id" {
            command = Command::new(folder.join("ultor-tunnel.exe"));
            command.args(["--managed", "id"]);
            payload = values.join("\n");
        } else {
            let game = PathBuf::from(&self.status.game);
            if !game::valid(&game) {
                return Err("game".into());
            }
            if game::running().0 {
                return Err("running".into());
            }
            let request = Request {
                mode: role.into(),
                invite: invite.clone(),
                game,
                binding,
                credentials: values,
            };
            request.arguments()?;
            payload = serde_json::to_string(&request).map_err(|_| "config")?;
            command = Command::new(folder.join("ultor-worker.exe"));
            command.arg("--broker");
        }
        let mut child = command
            .current_dir(&folder)
            .creation_flags(0x08000000)
            .stdin(Stdio::piped())
            .stdout(Stdio::piped())
            .stderr(Stdio::piped())
            .spawn()
            .map_err(|_| "runtime")?;
        if writeln!(child.stdin.as_mut().unwrap(), "{payload}").is_err() {
            let _ = child.kill();
            let _ = child.wait();
            return Err("ipc".into());
        }
        self.invite = invite;
        self.autoplay = autoplay;
        self.status.launched = false;
        self.status.packets = [0; 3];
        self.status.lan.clear();
        self.status.eos = false;
        let (sender, lines) = mpsc::sync_channel(256);
        let readers: [Box<dyn std::io::Read + Send>; 2] = [
            Box::new(child.stdout.take().unwrap()),
            Box::new(child.stderr.take().unwrap()),
        ];
        for (i, reader) in readers.into_iter().enumerate() {
            let sender = sender.clone();
            thread::spawn(move || {
                for line in BufReader::new(reader).lines().map_while(Result::ok) {
                    if sender.send((i == 1, line)).is_err() {
                        break;
                    }
                }
            });
        }
        self.status.phase = "login".into();
        self.status.mode = role.into();
        self.status.detail.clear();
        self.status.route.clear();
        self.status.rtt = None;
        let mut session = Session::new(child, lines);
        session.importing = importing;
        session.pending = pending;
        self.session = Some(session);
        Ok(())
    }
}

#[tauri::command]
fn snapshot(state: AppState<'_>) -> Result<Status, String> {
    let mut bridge = state.lock().map_err(|e| e.to_string())?;
    bridge.update();
    if bridge.status.phase.is_empty() {
        bridge.status.phase = "idle".into();
    }
    if bridge.next_scan.is_none_or(|t| t <= Instant::now()) {
        bridge.refresh_game();
    }
    bridge.status.custom = data_dir()?.join("developer").join("eos.ini").is_file();
    bridge.status.configured = credentials(None).is_ok();
    Ok(bridge.status.clone())
}
#[tauri::command]
fn start(
    role: String,
    friend: String,
    binding: bool,
    autoplay: bool,
    state: AppState<'_>,
) -> Result<(), String> {
    if !matches!(
        role.as_str(),
        "id" | "host" | "join" | "create" | "enter" | "remove"
    ) {
        return Err("role".into());
    }
    state
        .lock()
        .map_err(|_| "busy")?
        .start(&role, friend.trim(), None, binding, autoplay)
}
#[tauri::command]
fn action(name: String, state: AppState<'_>) -> Result<(), String> {
    let mut bridge = state.lock().map_err(|_| "busy")?;
    match name.as_str() {
        "test" if bridge.status.phase == "connected" => {
            let input = bridge
                .session
                .as_mut()
                .and_then(|s| s.child.stdin.as_mut())
                .ok_or("closed")?;
            writeln!(input, "test").map_err(|_| "ipc")?;
            bridge.status.lan = "testing".into();
        }
        "play" if bridge.status.phase == "connected" => launch(&mut bridge.status)?,
        "reset" if bridge.session.is_none() => {
            let f = overrides()?.join("eos.ini");
            if f.exists() {
                fs::remove_file(f).map_err(|_| "profile")?
            }
            bridge.status.code.clear();
            bridge.status.phase = "idle".into();
        }
        _ => return Err("busy".into()),
    }
    Ok(())
}
#[tauri::command]
async fn locate(state: AppState<'_>) -> Result<(), String> {
    if let Some(file) = rfd::AsyncFileDialog::new()
        .set_title("SR2_pc.exe")
        .add_filter("Saints Row 2", &["exe"])
        .pick_file()
        .await
    {
        if !game::valid(file.path()) {
            return Err("game".into());
        }
        let mut bridge = state.lock().map_err(|_| "busy")?;
        if bridge.session.is_some() {
            return Err("busy".into());
        }
        fs::write(
            data_dir()?.join("game.txt"),
            file.path().to_string_lossy().as_bytes(),
        )
        .map_err(|_| "profile")?;
        bridge.status.game = file.path().to_string_lossy().into_owned();
        bridge.next_scan = None;
    }
    Ok(())
}
#[tauri::command]
fn stop(state: AppState<'_>) -> Result<(), String> {
    let mut bridge = state.lock().map_err(|e| e.to_string())?;
    bridge.disconnect();
    Ok(())
}
fn read_settings(path: &Path) -> Result<Vec<u8>, String> {
    let mut bytes = Vec::new();
    fs::File::open(path)
        .and_then(|file| file.take(65537).read_to_end(&mut bytes))
        .map_err(|e| format!("Не удалось прочитать eos.ini: {e}"))?;
    if bytes.is_empty() || bytes.len() > 65536 {
        return Err("Выберите рабочий файл eos.ini".into());
    }
    Ok(bytes)
}

fn stage_settings(folder: &Path, data: &str) -> Result<tempfile::TempDir, String> {
    let dir = tempfile::tempdir_in(folder).map_err(|e| e.to_string())?;
    fs::write(dir.path().join("eos.ini"), data).map_err(|e| e.to_string())?;
    Ok(dir)
}

fn normalize_settings(bytes: &[u8]) -> Option<String> {
    let text = if let Some(utf16) = bytes.strip_prefix(&[0xff, 0xfe]) {
        if utf16.len() % 2 != 0 {
            return None;
        }
        String::from_utf16_lossy(
            &utf16
                .chunks_exact(2)
                .map(|pair| u16::from_le_bytes([pair[0], pair[1]]))
                .collect::<Vec<_>>(),
        )
    } else {
        String::from_utf8_lossy(bytes).into_owned()
    };
    let mut in_eos = false;
    if text.contains('\0') {
        return None;
    }
    let mut values = [None; 5];
    let keys = [
        "ProductId",
        "SandboxId",
        "DeploymentId",
        "ClientId",
        "ClientSecret",
    ];
    for line in text.trim_start_matches('﻿').lines().map(str::trim) {
        if line.starts_with('[') {
            in_eos = line.eq_ignore_ascii_case("[EOS]");
        }
        if !in_eos {
            continue;
        }
        if let Some((key, value)) = line.split_once('=') {
            if let Some(i) = keys
                .iter()
                .position(|name| name.eq_ignore_ascii_case(key.trim()))
            {
                let value = value.trim();
                let value = value
                    .strip_prefix('"')
                    .and_then(|v| v.strip_suffix('"'))
                    .or_else(|| value.strip_prefix('\'').and_then(|v| v.strip_suffix('\'')))
                    .unwrap_or(value);
                if values[i].is_some()
                    || value.is_empty()
                    || value.len() >= 255
                    || !value
                        .bytes()
                        .all(|b| b.is_ascii_graphic() && b != b'"' && b != b'\'')
                {
                    return None;
                }
                values[i] = Some(value);
            }
        }
    }
    let mut data = String::from("[EOS]\r\n");
    for (key, value) in keys.into_iter().zip(values) {
        data.push_str(&format!("{key}={}\r\n", value?));
    }
    Some(data)
}

#[tauri::command]
async fn import_settings(state: AppState<'_>) -> Result<bool, String> {
    let Some(file) = rfd::AsyncFileDialog::new()
        .add_filter("Настройки EOS", &["ini"])
        .pick_file()
        .await
    else {
        return Ok(false);
    };
    let bytes = read_settings(file.path()).map_err(|_| "config")?;
    let data = normalize_settings(&bytes).ok_or("config")?;
    state
        .lock()
        .map_err(|e| e.to_string())?
        .start("id", "", Some(data), false, false)?;
    Ok(true)
}

#[tauri::command]
fn screen_ready(window: tauri::Window) -> Result<(), String> {
    window.set_title("Ultor Relay").map_err(|_| "window".into())
}

// Exercise the exact packaged login path on a fresh CI runner. No UI, UAC,
// game, traffic forwarding or secret-bearing output is needed for this check.
fn verify_embedded_login() -> i32 {
    let Ok(values) = credentials(None) else {
        return 2;
    };
    if !values.iter().map(|s| Some(s.as_str())).eq(EMBEDDED)
        || overrides().map_or(true, |dir| dir.join("eos.ini").exists())
    {
        return 2;
    }
    let mut bridge = Bridge::default();
    if bridge.start("id", "", None, false, false).is_err() {
        return 3;
    }
    while bridge.session.is_some() {
        thread::sleep(Duration::from_millis(40));
        bridge.update();
    }
    if bridge.status.phase == "idle" && player_code(&bridge.status.code) {
        0
    } else {
        4
    }
}
fn main() {
    if std::env::args_os()
        .nth(1)
        .is_some_and(|s| s == "--verify-eos")
    {
        std::process::exit(verify_embedded_login());
    }
    let mut bridge = Bridge::default();
    let saved = data_dir()
        .ok()
        .and_then(|dir| fs::read_to_string(dir.join("game.txt")).ok())
        .map(PathBuf::from);
    if let Some(game) = game::detect(saved) {
        bridge.status.game = game.to_string_lossy().into_owned();
    }
    let state = Arc::new(Mutex::new(bridge));
    let monitor = Arc::downgrade(&state);
    thread::spawn(move || loop {
        thread::sleep(Duration::from_millis(250));
        let Some(state) = monitor.upgrade() else {
            break;
        };
        if let Ok(mut bridge) = state.lock() {
            bridge.update();
        };
    });
    tauri::Builder::default()
        .manage(state)
        .invoke_handler(tauri::generate_handler![
            snapshot,
            start,
            stop,
            import_settings,
            screen_ready,
            locate,
            action
        ])
        .on_window_event(|window, event| {
            if let tauri::WindowEvent::CloseRequested { .. } = event {
                let state = window.state::<Arc<Mutex<Bridge>>>();
                if let Ok(mut bridge) = state.lock() {
                    if let Some(mut session) = bridge.session.take() {
                        session.child.stdin.take();
                        let deadline = Instant::now() + Duration::from_secs(3);
                        while Instant::now() < deadline {
                            for _ in session.lines.try_iter().take(128) {}
                            if matches!(session.child.try_wait(), Ok(Some(_))) {
                                return;
                            }
                            thread::sleep(Duration::from_millis(25));
                        }
                        if session.child.kill().is_ok() {
                            let _ = session.child.wait();
                        }
                    }
                };
            }
        })
        .run(tauri::generate_context!())
        .expect("start desktop companion");
}

#[cfg(test)]
mod tests {
    use super::*;

    #[test]
    fn validates_complete_ini_and_invite_codes() {
        let config =
            "[EOS]\r\nProductId=a\r\nSandboxId=b\r\nDeploymentId=c\r\nClientId=d\r\nClientSecret=e";
        let normalized = normalize_settings(config.as_bytes()).unwrap();
        assert_eq!(
            normalize_settings(format!("\u{feff}{config}").as_bytes()).unwrap(),
            normalized
        );
        assert!(normalize_settings(format!("{config}\nCLIENTID=x").as_bytes()).is_none());
        assert!(normalize_settings(format!("{config}\0").as_bytes()).is_none());
        let mut utf16 = vec![0xff, 0xfe];
        utf16.extend(config.encode_utf16().flat_map(u16::to_le_bytes));
        assert_eq!(normalize_settings(&utf16).unwrap(), normalized);
        assert!(
            normalize_settings(config.replace("ClientSecret=e", "ClientSecret=").as_bytes())
                .is_none()
        );
        assert!(player_code("1234567890abcdef1234567890ABCDEF"));
        assert!(!player_code("1234567890abcdef1234567890ABCDE?"));
    }

    #[test]
    fn stats_and_room_are_explicit() {
        let child = Command::new("cmd.exe")
            .args(["/C", "exit", "0"])
            .spawn()
            .unwrap();
        let (send, lines) = mpsc::channel();
        let mut bridge = Bridge {
            session: Some(Session::new(child, lines)),
            invite: "ABCDEFGHJKLM".into(),
            ..Bridge::default()
        };
        send.send((false, "Room ready".into())).unwrap();
        bridge.update();
        assert_eq!(bridge.status.room, "ABCDEFGHJKLM");
        for line in [
            "Room waiting",
            "Firewall ok",
            "Route: direct",
            "Peer connected.",
            "Connected | LAN packets sent 12, received 10, dropped 2",
            "LAN ok 48",
            "RTT 34",
        ] {
            send.send((false, line.into())).unwrap();
        }
        bridge.update();
        assert!(bridge.status.room.is_empty());
        assert_eq!(bridge.status.packets, [12, 10, 2]);
        assert_eq!(bridge.status.lan, "ok 48");
        assert_eq!(bridge.status.route, "direct");
        assert_eq!(bridge.status.rtt, Some(34));
        send.send((false, "Route: relay".into())).unwrap();
        bridge.update();
        assert_eq!(bridge.status.route, "relay");
        assert_eq!(bridge.status.rtt, None);
        for (msg, rtt) in [
            ("RTT 99", Some(99)),
            ("RTT unknown", None),
            ("RTT 52", Some(52)),
            ("Lost peer heartbeat.", None),
            ("RTT 11", None),
        ] {
            send.send((false, msg.into())).unwrap();
            bridge.update();
            assert_eq!(bridge.status.rtt, rtt);
        }
        bridge.session.as_mut().unwrap().child.wait().unwrap();
    }

    #[test]
    fn presents_waiting_connected_and_reconnected_states() {
        let child = Command::new("cmd.exe")
            .args(["/C", "exit", "0"])
            .spawn()
            .unwrap();
        let (sender, lines) = mpsc::channel();
        let mut bridge = Bridge {
            session: Some(Session::new(child, lines)),
            ..Bridge::default()
        };
        for (line, phase) in [
            ("SR2 EOS adapter: ready", "waiting"),
            ("Refreshing peer connection.", "waiting"),
            ("Peer connected. Open LAN co-op on both PCs.", "connected"),
            ("EOS peer closed: 3", "waiting"),
            ("Peer connected. Open LAN co-op on both PCs.", "connected"),
            ("Lost peer heartbeat. Waiting for reconnection.", "waiting"),
            ("Peer connected. Open LAN co-op on both PCs.", "connected"),
        ] {
            sender.send((false, line.into())).unwrap();
            bridge.update();
            assert_eq!(bridge.status.phase, phase);
        }
        bridge.session.as_mut().unwrap().child.wait().unwrap();
    }

    #[test]
    fn stalled_disconnect_releases_session_and_allows_restart() {
        let mut bridge = Bridge::default();
        for _ in 0..2 {
            let child = Command::new("ping.exe")
                .args(["-n", "30", "127.0.0.1"])
                .stdin(Stdio::piped())
                .stdout(Stdio::null())
                .spawn()
                .unwrap();
            let (sender, lines) = mpsc::channel();
            bridge.session = Some(Session::new(child, lines));
            bridge.disconnect();
            sender.send((false, "Peer connected.".into())).unwrap();
            bridge.update();
            assert_eq!(bridge.status.phase, "stopping");
            bridge.session.as_mut().unwrap().stop_deadline = Some(Instant::now());
            for _ in 0..100 {
                bridge.update();
                if bridge.session.is_none() {
                    break;
                }
                thread::sleep(Duration::from_millis(20));
            }
            assert!(bridge.session.is_none());
            assert_eq!(bridge.status.phase, "idle");
        }
    }

    #[test]
    fn stalled_login_is_an_error_and_cannot_commit_settings() {
        let child = Command::new("ping.exe")
            .args(["-n", "30", "127.0.0.1"])
            .stdin(Stdio::piped())
            .stdout(Stdio::null())
            .spawn()
            .unwrap();
        let (_sender, lines) = mpsc::channel();
        let mut session = Session::new(child, lines);
        session.deadline = Instant::now();
        let mut bridge = Bridge {
            session: Some(session),
            ..Bridge::default()
        };
        bridge.update();
        assert_eq!(bridge.status.phase, "stopping");
        bridge.session.as_mut().unwrap().stop_deadline = Some(Instant::now());
        for _ in 0..100 {
            bridge.update();
            if bridge.session.is_none() {
                break;
            }
            thread::sleep(Duration::from_millis(20));
        }
        assert!(bridge.session.is_none());
        assert_eq!(bridge.status.phase, "error");
    }

    #[test]
    fn only_a_successful_login_commits_settings() {
        let dir = tempfile::tempdir().unwrap();
        let config = dir.path().join("eos.ini");
        fs::write(&config, "previous").unwrap();
        for (exit, code, expected) in [
            ("1", true, "previous"),
            ("0", false, "previous"),
            ("0", true, "new"),
        ] {
            let child = Command::new("cmd.exe")
                .args(["/C", "exit", exit])
                .spawn()
                .unwrap();
            let (sender, lines) = mpsc::channel();
            let mut session = Session::new(child, lines);
            session.importing = true;
            session.pending = Some(stage_settings(dir.path(), "new").unwrap());
            let mut bridge = Bridge::default();
            bridge.status.mode = "id".into();
            bridge.status.code = "1".repeat(32);
            if code {
                sender
                    .send((false, format!("Your player ID: {}", "2".repeat(32))))
                    .unwrap();
            }
            sender.send((true, "EOS failure".into())).unwrap();
            sender
                .send((false, "Accepted friend request".into()))
                .unwrap();
            drop(sender);
            session.child.wait().unwrap();
            bridge.session = Some(session);
            bridge.update();
            assert_eq!(fs::read_to_string(&config).unwrap(), expected);
            if expected == "previous" {
                assert_eq!(bridge.status.detail, "eos");
                assert_eq!(bridge.status.code, "1".repeat(32));
            } else {
                assert_eq!(bridge.status.code, "2".repeat(32));
            }
        }
    }
}
