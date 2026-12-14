#![cfg_attr(not(debug_assertions), windows_subsystem = "windows")]

use serde::Serialize;
use std::{
    fs,
    io::{BufRead, BufReader, Write},
    os::windows::process::CommandExt,
    path::PathBuf,
    process::{Child, Command, Stdio},
    sync::{mpsc, Mutex},
    thread,
    time::{Duration, Instant},
};
use tauri::{Manager, State};

#[derive(Clone, Default, Serialize)]
struct Status {
    configured: bool,
    code: String,
    phase: String,
    mode: String,
    detail: String,
    route: String,
}
struct Session {
    child: Child,
    stop_deadline: Option<Instant>,
    lines: mpsc::Receiver<String>,
}
#[derive(Default)]
struct Bridge {
    status: Status,
    session: Option<Session>,
}
type AppState<'a> = State<'a, Mutex<Bridge>>;

fn runtime() -> Result<PathBuf, String> {
    let path = std::env::current_exe().map_err(|e| e.to_string())?;
    Ok(path.parent().ok_or("Не найдена папка приложения")?.join("runtime"))
}

fn player_code(value: &str) -> bool {
    value.len() == 32 && value.bytes().all(|b| b.is_ascii_hexdigit())
}

impl Bridge {
    fn disconnect(&mut self) {
        if let Some(session) = self.session.as_mut() {
            session.child.stdin.take();
            session.stop_deadline.get_or_insert_with(|| Instant::now() + Duration::from_secs(3));
            self.status.phase = "stopping".into();
            self.status.route.clear();
            self.status.detail.clear();
        }
    }

    fn update(&mut self) {
        let Some(session) = self.session.as_mut() else { return };
        if session.stop_deadline.is_some_and(|deadline| Instant::now() >= deadline) {
            match session.child.try_wait() {
                Ok(Some(_)) => {}
                Ok(None) if session.child.kill().is_ok() => return,
                _ => {
                    self.status.phase = "error".into();
                    self.status.detail = "Не удалось отключиться. Закройте компаньон и повторите попытку.".into();
                    return;
                }
            }
            self.session = None;
            self.status.phase = "idle".into();
            return;
        }
        let mut drained = false;
        for _ in 0..128 {
            let line = match session.lines.try_recv() {
                Ok(line) => line,
                Err(mpsc::TryRecvError::Disconnected) => { drained = true; break; }
                Err(mpsc::TryRecvError::Empty) => break,
            };
            if session.stop_deadline.is_some() { continue; }
            if let Some(code) = line.strip_prefix("Your player ID: ").filter(|code| player_code(code)) {
                self.status.code = code.into();
            } else if line.starts_with("Peer connected.") {
                self.status.phase = "connected".into();
                self.status.detail.clear();
            } else if let Some(route) = line.strip_prefix("Route: ") {
                self.status.route = route.into();
            } else if line.starts_with("Lost peer") || line.starts_with("EOS peer closed") || line.starts_with("Refreshing peer") {
                self.status.phase = "waiting".into();
                self.status.route.clear();
                self.status.detail = "Восстанавливаем связь…".into();
            } else if line.starts_with("SR2 EOS adapter:") {
                self.status.phase = "waiting".into();
            } else if !line.contains("LAN packets sent") {
                self.status.detail = line.chars().take(260).collect();
            }
        }
        if drained {
            if let Ok(Some(exit)) = session.child.try_wait() {
                self.status.phase = if exit.success() || session.child.stdin.is_none() {"idle"} else {"error"}.into();
                self.status.route.clear();
                self.session = None;
            }
        }
    }

    fn start(&mut self, role: &str, friend: &str) -> Result<(), String> {
        self.update();
        if self.session.is_some() { return Err("Сначала отключитесь".into()); }
        let folder = runtime()?;
        if !folder.join("eos.ini").is_file() { return Err("Выберите рабочий файл eos.ini".into()); }
        let mut command = Command::new(folder.join("sr2-eos.exe"));
        command.current_dir(&folder).args(["--gui", role]);
        if role != "id" {
            if !player_code(friend) || friend.eq_ignore_ascii_case(&self.status.code) {
                return Err("Введите код друга из 32 шестнадцатеричных символов".into());
            }
            command.arg(friend);
        }
        let mut child = command.creation_flags(0x08000000)
            .stdin(Stdio::piped()).stdout(Stdio::piped()).stderr(Stdio::piped())
            .spawn().map_err(|e| format!("Не удалось запустить сетевой мост: {e}"))?;
        let (sender, lines) = mpsc::sync_channel(256);
        let readers: [Box<dyn std::io::Read + Send>; 2] =
            [Box::new(child.stdout.take().unwrap()), Box::new(child.stderr.take().unwrap())];
        for reader in readers {
            let sender = sender.clone();
            thread::spawn(move || {
                for line in BufReader::new(reader).lines().map_while(Result::ok) {
                    if sender.send(line).is_err() { break; }
                }
            });
        }
        self.status.phase = "login".into();
        self.status.mode = role.into();
        self.status.detail.clear();
        self.status.route.clear();
        self.session = Some(Session { child, lines, stop_deadline: None });
        Ok(())
    }
}

#[tauri::command]
fn snapshot(state: AppState<'_>) -> Result<Status, String> {
    let mut bridge = state.lock().map_err(|e| e.to_string())?;
    bridge.update();
    if bridge.status.phase.is_empty() { bridge.status.phase = "idle".into(); }
    bridge.status.configured = runtime()?.join("eos.ini").is_file();
    Ok(bridge.status.clone())
}
#[tauri::command]
fn start(role: String, friend: String, state: AppState<'_>) -> Result<(), String> {
    if !matches!(role.as_str(), "id" | "host" | "join") { return Err("Неизвестная роль".into()); }
    state.lock().map_err(|e| e.to_string())?.start(&role, friend.trim())
}
#[tauri::command]
fn stop(state: AppState<'_>) -> Result<(), String> {
    let mut bridge = state.lock().map_err(|e| e.to_string())?;
    bridge.disconnect();
    Ok(())
}
fn valid_settings(bytes: &[u8]) -> bool {
    let text = if let Some(utf16) = bytes.strip_prefix(&[0xff, 0xfe]) {
        if utf16.len() % 2 != 0 { return false; }
        String::from_utf16_lossy(&utf16.chunks_exact(2)
            .map(|pair| u16::from_le_bytes([pair[0], pair[1]])).collect::<Vec<_>>())
    } else {
        String::from_utf8_lossy(bytes).into_owned()
    };
    let mut in_eos = false;
    let mut present = [false; 5];
    let keys = ["ProductId", "SandboxId", "DeploymentId", "ClientId", "ClientSecret"];
    for line in text.trim_start_matches('﻿').lines().map(str::trim) {
        if line.starts_with('[') { in_eos = line.eq_ignore_ascii_case("[EOS]"); }
        if !in_eos { continue; }
        if let Some((key, value)) = line.split_once('=') {
            if let Some(i) = keys.iter().position(|name| name.eq_ignore_ascii_case(key.trim())) {
                let value = value.trim().trim_matches('"');
                present[i] = !value.is_empty() && value.len() < 255 &&
                    value.bytes().all(|byte| byte.is_ascii_graphic());
            }
        }
    }
    present.into_iter().all(|value| value)
}

#[tauri::command]
async fn import_settings(state: AppState<'_>) -> Result<bool, String> {
    let Some(file) = rfd::AsyncFileDialog::new().add_filter("Настройки EOS", &["ini"]).pick_file().await else {
        return Ok(false);
    };
    let mut bridge = state.lock().map_err(|e| e.to_string())?;
    if bridge.session.is_some() { return Err("Сначала отключитесь".into()); }
    let bytes = fs::read(file.path()).map_err(|e| e.to_string())?;
    if bytes.is_empty() || bytes.len() > 65536 { return Err("Выберите рабочий файл eos.ini".into()); }
    if !valid_settings(&bytes) { return Err("В eos.ini должны быть заполнены все пять параметров EOS".into()); }
    let dir = runtime()?;
    let mut temporary = tempfile::NamedTempFile::new_in(&dir).map_err(|e| e.to_string())?;
    temporary.write_all(&bytes).map_err(|e| e.to_string())?;
    temporary.persist(dir.join("eos.ini")).map_err(|e| e.to_string())?;
    bridge.status = Status::default();
    bridge.start("id", "")?;
    Ok(true)
}

#[tauri::command]
fn screen_ready(window: tauri::Window, configured: bool) -> Result<(), String> {
    let title = if configured { "Компаньон · Совместная игра" } else { "Компаньон · Настройка" };
    window.set_title(title).map_err(|error| error.to_string())
}

fn main() {
    tauri::Builder::default()
        .manage(Mutex::new(Bridge::default()))
        .invoke_handler(tauri::generate_handler![snapshot, start, stop, import_settings, screen_ready])
        .on_window_event(|window, event| {
            if let tauri::WindowEvent::CloseRequested { .. } = event {
                let state = window.state::<Mutex<Bridge>>();
                if let Ok(mut bridge) = state.lock() {
                    if let Some(mut session) = bridge.session.take() {
                        session.child.stdin.take();
                        let deadline = Instant::now() + Duration::from_secs(3);
                        while Instant::now() < deadline {
                            while session.lines.try_recv().is_ok() {}
                            if matches!(session.child.try_wait(), Ok(Some(_))) { return; }
                            thread::sleep(Duration::from_millis(25));
                        }
                        let _ = session.child.kill();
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
        let config = "[EOS]\r\nProductId=a\r\nSandboxId=b\r\nDeploymentId=c\r\nClientId=d\r\nClientSecret=e";
        assert!(valid_settings(config.as_bytes()));
        let mut utf16 = vec![0xff, 0xfe];
        utf16.extend(config.encode_utf16().flat_map(u16::to_le_bytes));
        assert!(valid_settings(&utf16));
        assert!(!valid_settings(config.replace("ClientSecret=e", "ClientSecret=").as_bytes()));
        assert!(player_code("1234567890abcdef1234567890ABCDEF"));
        assert!(!player_code("1234567890abcdef1234567890ABCDE?"));
    }

    #[test]
    fn presents_waiting_connected_and_reconnected_states() {
        let child = Command::new("cmd.exe").args(["/C", "exit", "0"]).spawn().unwrap();
        let (sender, lines) = mpsc::channel();
        let mut bridge = Bridge {session: Some(Session { child, lines, stop_deadline: None }), ..Bridge::default()};
        for (line, phase) in [
            ("SR2 EOS adapter: ready", "waiting"),
            ("Refreshing peer connection.", "waiting"),
            ("Peer connected. Open LAN co-op on both PCs.", "connected"),
            ("EOS peer closed: 3", "waiting"),
            ("Peer connected. Open LAN co-op on both PCs.", "connected"),
            ("Lost peer heartbeat. Waiting for reconnection.", "waiting"),
            ("Peer connected. Open LAN co-op on both PCs.", "connected"),
        ] {
            sender.send(line.into()).unwrap();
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
                .stdin(Stdio::piped()).stdout(Stdio::null()).spawn().unwrap();
            let (sender, lines) = mpsc::channel();
            bridge.session = Some(Session { child, lines, stop_deadline: None });
            bridge.disconnect();
            sender.send("Peer connected.".into()).unwrap();
            bridge.update();
            assert_eq!(bridge.status.phase, "stopping");
            bridge.session.as_mut().unwrap().stop_deadline = Some(Instant::now());
            for _ in 0..100 {
                bridge.update();
                if bridge.session.is_none() { break; }
                thread::sleep(Duration::from_millis(20));
            }
            assert!(bridge.session.is_none());
            assert_eq!(bridge.status.phase, "idle");
        }
    }
}
