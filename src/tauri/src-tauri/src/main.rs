#![cfg_attr(not(debug_assertions), windows_subsystem = "windows")]

use serde::Serialize;
use std::{
    fs,
    io::{BufRead, BufReader, Read},
    os::windows::process::CommandExt,
    path::{Path, PathBuf},
    process::{Child, Command, Stdio},
    sync::{mpsc, Arc, Mutex},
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
            child, lines, stop_deadline: None, pending: None, importing: false,
            deadline: Instant::now() + Duration::from_secs(120),
            timed_out: false, identity: None, failure: None,
        }
    }

    fn finish_import(&self) -> Result<(), String> {
        if !self.importing { return Ok(()); }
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
}
type AppState<'a> = State<'a, Arc<Mutex<Bridge>>>;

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
        let mut drained = false;
        for _ in 0..128 {
            let (stderr, line) = match session.lines.try_recv() {
                Ok(line) => line,
                Err(mpsc::TryRecvError::Disconnected) => { drained = true; break; }
                Err(mpsc::TryRecvError::Empty) => break,
            };
            if session.stop_deadline.is_some() { continue; }
            if stderr {
                session.failure.get_or_insert_with(|| line.chars().take(260).collect());
            } else if let Some(code) = line.strip_prefix("Your player ID: ").filter(|code| player_code(code)) {
                let code = code.to_ascii_lowercase();
                if self.status.mode != "id" {
                    self.status.code = code.clone();
                }
                session.identity = Some(code);
            } else if line.starts_with("Peer connected.") {
                self.status.phase = "connected".into();
                self.status.detail.clear();
            } else if let Some(route @ ("direct" | "relay")) = line.strip_prefix("Route: ") {
                self.status.route = route.into();
            } else if line.starts_with("Lost peer") || line.starts_with("EOS peer closed") || line.starts_with("Refreshing peer") {
                self.status.phase = "waiting".into();
                self.status.route.clear();
                self.status.detail = "Восстанавливаем связь…".into();
            } else if line.starts_with("SR2 EOS adapter:") {
                self.status.phase = "waiting".into();
            }
            // Only regular bridge health reports extend the watchdog during gameplay.
            if line.starts_with("Connected | LAN packets") || line.starts_with("Waiting for friend | LAN packets") {
                session.deadline = Instant::now() + Duration::from_secs(45);
            }
        }
        let now = Instant::now();
        if session.stop_deadline.is_none() && now >= session.deadline {
            session.timed_out = true;
            self.disconnect();
            return;
        }
        let forced = session.stop_deadline.is_some_and(|deadline| now >= deadline);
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
                if forced { let _ = session.child.kill(); } else { self.disconnect(); }
                return;
            }
            _ => return,
        };
        let session = self.session.take().unwrap();
        self.status.route.clear();
        self.status.detail.clear();
        let result = if session.timed_out {
            Err(session.failure.unwrap_or_else(|| "Сетевой мост перестал отвечать. Подключитесь снова.".into()))
        } else if session.stop_deadline.is_some() {
            Ok(())
        } else if exit.success() && self.status.mode == "id" && session.identity.is_some() {
            session.finish_import().map(|()| self.status.code = session.identity.unwrap())
        } else {
            Err(session.failure.unwrap_or_else(|| format!("Сетевой мост завершился ({exit}). Проверьте файлы в папке runtime.")))
        };
        self.status.phase = match result {
            Ok(()) => "idle",
            Err(message) => { self.status.detail = message; "error" }
        }.into();
    }

    fn start(&mut self, role: &str, friend: &str, import: Option<String>) -> Result<(), String> {
        self.update();
        if self.session.is_some() { return Err("Сначала отключитесь".into()); }
        let folder = runtime()?;
        // The native INI reader expects ANSI. Validate existing files as well as imports.
        let importing = import.is_some();
        let pending = match import {
            Some(data) => Some(stage_settings(&folder, &data)?),
            None => {
                let bytes = read_settings(&folder.join("eos.ini"))?;
                let data = normalize_settings(&bytes).ok_or("Проверьте пять параметров в разделе [EOS] файла eos.ini")?;
                if bytes == data.as_bytes() { None } else { Some(stage_settings(&folder, &data)?) }
            }
        };
        let mut command = Command::new(folder.join("sr2-eos.exe"));
        command.current_dir(pending.as_ref().map_or(folder.as_path(), |dir| dir.path())).args(["--gui", role]);
        if role != "id" {
            if !player_code(friend) || friend.eq_ignore_ascii_case(&self.status.code) {
                return Err("Введите код друга из 32 шестнадцатеричных символов".into());
            }
            command.arg(friend.to_ascii_lowercase());
        }
        let mut child = command.creation_flags(0x08000000)
            .stdin(Stdio::piped()).stdout(Stdio::piped()).stderr(Stdio::piped())
            .spawn().map_err(|e| format!("Не удалось запустить сетевой мост: {e}"))?;
        let (sender, lines) = mpsc::sync_channel(256);
        let readers: [Box<dyn std::io::Read + Send>; 2] =
            [Box::new(child.stdout.take().unwrap()), Box::new(child.stderr.take().unwrap())];
        for (i, reader) in readers.into_iter().enumerate() {
            let sender = sender.clone();
            thread::spawn(move || {
                for line in BufReader::new(reader).lines().map_while(Result::ok) {
                    if sender.send((i == 1, line)).is_err() { break; }
                }
            });
        }
        self.status.phase = "login".into();
        self.status.mode = role.into();
        self.status.detail.clear();
        self.status.route.clear();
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
    if bridge.status.phase.is_empty() { bridge.status.phase = "idle".into(); }
    bridge.status.configured = runtime()?.join("eos.ini").is_file();
    Ok(bridge.status.clone())
}
#[tauri::command]
fn start(role: String, friend: String, state: AppState<'_>) -> Result<(), String> {
    if !matches!(role.as_str(), "id" | "host" | "join") { return Err("Неизвестная роль".into()); }
    state.lock().map_err(|e| e.to_string())?.start(&role, friend.trim(), None)
}
#[tauri::command]
fn stop(state: AppState<'_>) -> Result<(), String> {
    let mut bridge = state.lock().map_err(|e| e.to_string())?;
    bridge.disconnect();
    Ok(())
}
fn read_settings(path: &Path) -> Result<Vec<u8>, String> {
    let mut bytes = Vec::new();
    fs::File::open(path).and_then(|file| file.take(65537).read_to_end(&mut bytes))
        .map_err(|e| format!("Не удалось прочитать eos.ini: {e}"))?;
    if bytes.is_empty() || bytes.len() > 65536 { return Err("Выберите рабочий файл eos.ini".into()); }
    Ok(bytes)
}

fn stage_settings(folder: &Path, data: &str) -> Result<tempfile::TempDir, String> {
    let dir = tempfile::tempdir_in(folder).map_err(|e| e.to_string())?;
    fs::write(dir.path().join("eos.ini"), data).map_err(|e| e.to_string())?;
    Ok(dir)
}

fn normalize_settings(bytes: &[u8]) -> Option<String> {
    let text = if let Some(utf16) = bytes.strip_prefix(&[0xff, 0xfe]) {
        if utf16.len() % 2 != 0 { return None; }
        String::from_utf16_lossy(&utf16.chunks_exact(2)
            .map(|pair| u16::from_le_bytes([pair[0], pair[1]])).collect::<Vec<_>>())
    } else {
        String::from_utf8_lossy(bytes).into_owned()
    };
    let mut in_eos = false;
    if text.contains('\0') { return None; }
    let mut values = [None; 5];
    let keys = ["ProductId", "SandboxId", "DeploymentId", "ClientId", "ClientSecret"];
    for line in text.trim_start_matches('﻿').lines().map(str::trim) {
        if line.starts_with('[') { in_eos = line.eq_ignore_ascii_case("[EOS]"); }
        if !in_eos { continue; }
        if let Some((key, value)) = line.split_once('=') {
            if let Some(i) = keys.iter().position(|name| name.eq_ignore_ascii_case(key.trim())) {
                let value = value.trim();
                let value = value.strip_prefix('"').and_then(|v| v.strip_suffix('"'))
                    .or_else(|| value.strip_prefix('\'').and_then(|v| v.strip_suffix('\'')))
                    .unwrap_or(value);
                if values[i].is_some() || value.is_empty() || value.len() >= 255 ||
                    !value.bytes().all(|b| b.is_ascii_graphic() && b != b'"' && b != b'\'') {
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
    let Some(file) = rfd::AsyncFileDialog::new().add_filter("Настройки EOS", &["ini"]).pick_file().await else {
        return Ok(false);
    };
    let bytes = read_settings(file.path())?;
    let data = normalize_settings(&bytes).ok_or("В eos.ini должны быть заполнены все пять параметров EOS без повторов")?;
    state.lock().map_err(|e| e.to_string())?.start("id", "", Some(data))?;
    Ok(true)
}

#[tauri::command]
fn screen_ready(window: tauri::Window, configured: bool) -> Result<(), String> {
    let title = if configured { "Компаньон · Совместная игра" } else { "Компаньон · Настройка" };
    window.set_title(title).map_err(|error| error.to_string())
}

fn main() {
    // A minimized WebView can throttle JS timers. Keep servicing the bridge independently.
    let state = Arc::new(Mutex::new(Bridge::default()));
    let monitor = Arc::downgrade(&state);
    thread::spawn(move || loop {
        thread::sleep(Duration::from_millis(250));
        let Some(state) = monitor.upgrade() else { break };
        if let Ok(mut bridge) = state.lock() { bridge.update(); };
    });
    tauri::Builder::default()
        .manage(state)
        .invoke_handler(tauri::generate_handler![snapshot, start, stop, import_settings, screen_ready])
        .on_window_event(|window, event| {
            if let tauri::WindowEvent::CloseRequested { .. } = event {
                let state = window.state::<Arc<Mutex<Bridge>>>();
                if let Ok(mut bridge) = state.lock() {
                    if let Some(mut session) = bridge.session.take() {
                        session.child.stdin.take();
                        let deadline = Instant::now() + Duration::from_secs(3);
                        while Instant::now() < deadline {
                            for _ in session.lines.try_iter().take(128) {}
                            if matches!(session.child.try_wait(), Ok(Some(_))) { return; }
                            thread::sleep(Duration::from_millis(25));
                        }
                        if session.child.kill().is_ok() { let _ = session.child.wait(); }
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
        let normalized = normalize_settings(config.as_bytes()).unwrap();
        assert_eq!(normalize_settings(format!("\u{feff}{config}").as_bytes()).unwrap(), normalized);
        assert!(normalize_settings(format!("{config}\nCLIENTID=x").as_bytes()).is_none());
        assert!(normalize_settings(format!("{config}\0").as_bytes()).is_none());
        let mut utf16 = vec![0xff, 0xfe];
        utf16.extend(config.encode_utf16().flat_map(u16::to_le_bytes));
        assert_eq!(normalize_settings(&utf16).unwrap(), normalized);
        assert!(normalize_settings(config.replace("ClientSecret=e", "ClientSecret=").as_bytes()).is_none());
        assert!(player_code("1234567890abcdef1234567890ABCDEF"));
        assert!(!player_code("1234567890abcdef1234567890ABCDE?"));
    }

    #[test]
    fn presents_waiting_connected_and_reconnected_states() {
        let child = Command::new("cmd.exe").args(["/C", "exit", "0"]).spawn().unwrap();
        let (sender, lines) = mpsc::channel();
        let mut bridge = Bridge {session: Some(Session::new(child, lines)), ..Bridge::default()};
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
                .stdin(Stdio::piped()).stdout(Stdio::null()).spawn().unwrap();
            let (sender, lines) = mpsc::channel();
            bridge.session = Some(Session::new(child, lines));
            bridge.disconnect();
            sender.send((false, "Peer connected.".into())).unwrap();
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

    #[test]
    fn stalled_login_is_an_error_and_cannot_commit_settings() {
        let child = Command::new("ping.exe").args(["-n", "30", "127.0.0.1"])
            .stdin(Stdio::piped()).stdout(Stdio::null()).spawn().unwrap();
        let (_sender, lines) = mpsc::channel();
        let mut session = Session::new(child, lines);
        session.deadline = Instant::now();
        let mut bridge = Bridge {session: Some(session), ..Bridge::default()};
        bridge.update();
        assert_eq!(bridge.status.phase, "stopping");
        bridge.session.as_mut().unwrap().stop_deadline = Some(Instant::now());
        for _ in 0..100 {
            bridge.update();
            if bridge.session.is_none() { break; }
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
        for (exit, code, expected) in [("1", true, "previous"), ("0", false, "previous"), ("0", true, "new")] {
            let child = Command::new("cmd.exe").args(["/C", "exit", exit]).spawn().unwrap();
            let (sender, lines) = mpsc::channel();
            let mut session = Session::new(child, lines);
            session.importing = true;
            session.pending = Some(stage_settings(dir.path(), "new").unwrap());
            let mut bridge = Bridge::default();
            bridge.status.mode = "id".into();
            bridge.status.code = "1".repeat(32);
            if code { sender.send((false, format!("Your player ID: {}", "2".repeat(32)))).unwrap(); }
            sender.send((true, "EOS failure".into())).unwrap();
            sender.send((false, "Accepted friend request".into())).unwrap();
            drop(sender);
            session.child.wait().unwrap();
            bridge.session = Some(session);
            bridge.update();
            assert_eq!(fs::read_to_string(&config).unwrap(), expected);
            if expected == "previous" {
                assert_eq!(bridge.status.detail, "EOS failure");
                assert_eq!(bridge.status.code, "1".repeat(32));
            } else {
                assert_eq!(bridge.status.code, "2".repeat(32));
            }
        }
    }
}
