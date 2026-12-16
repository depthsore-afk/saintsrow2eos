mod ipc;
use std::{
    env,
    fs::File,
    io::{BufRead, BufReader, Read, Write},
    net::{Ipv4Addr, UdpSocket},
    os::windows::process::CommandExt,
    path::Path,
    process::{Command, Stdio},
    sync::mpsc,
    thread,
    time::{Duration, Instant},
};
use ultor_worker::{game, random_code, Request};
use windows_sys::Win32::System::SystemInformation::GetSystemDirectoryW;

fn firewall(game: &Path, side: u8, clean: bool) -> bool {
    let mut path = [0u16; 512];
    let len = unsafe { GetSystemDirectoryW(path.as_mut_ptr(), 512) } as usize;
    if len == 0 || len >= 512 {
        return false;
    }
    let system = String::from_utf16_lossy(&path[..len]);
    let mut cmd = Command::new(Path::new(&system).join(r"WindowsPowerShell\v1.0\powershell.exe"));
    cmd.current_dir(&system)
        .args([
            "-NonInteractive",
            "-NoProfile",
            "-Command",
            include_str!("firewall.ps1"),
        ])
        .env(
            "PSModulePath",
            Path::new(&system).join(r"WindowsPowerShell\v1.0\Modules"),
        )
        .env("ULTOR_SIDE", side.to_string())
        .env("ULTOR_GAME", game)
        .env("ULTOR_WORKER", env::current_exe().unwrap())
        .env("ULTOR_CLEAN", if clean { "yes" } else { "no" })
        .creation_flags(0x08000000)
        .stdin(Stdio::null())
        .stdout(Stdio::null())
        .stderr(Stdio::null());
    let Ok(mut child) = cmd.spawn() else {
        return false;
    };
    let until = Instant::now() + Duration::from_secs(if clean { 4 } else { 18 });
    while Instant::now() < until {
        if let Ok(Some(status)) = child.try_wait() {
            return status.success();
        }
        thread::sleep(Duration::from_millis(60));
    }
    let _ = child.kill();
    let _ = child.wait();
    false
}
struct Diagnostics {
    socket: UdpSocket,
    sender: UdpSocket,
    peer: Ipv4Addr,
    probe: Option<(String, Instant)>,
}
impl Diagnostics {
    fn new(side: u8) -> std::io::Result<Self> {
        let socket = UdpSocket::bind(("0.0.0.0", 37409))?;
        socket.set_nonblocking(true)?;
        let sender = UdpSocket::bind((Ipv4Addr::new(10, 203, 72, side), 0))?;
        sender.set_broadcast(true)?;
        sender.set_nonblocking(true)?;
        Ok(Self {
            socket,
            sender,
            peer: Ipv4Addr::new(10, 203, 72, 3 - side),
            probe: None,
        })
    }
    fn step(&mut self, test: bool, pipe: &mut File) -> std::io::Result<()> {
        if test {
            let key = format!("ULTOR?{}", random_code().map_err(std::io::Error::other)?);
            self.sender
                .send_to(key.as_bytes(), ("10.203.72.3", 37409))?;
            self.probe = Some((key, Instant::now()));
        }
        for sock in [&self.socket, &self.sender] {
            let mut buf = [0; 64];
            if let Ok((n, src)) = sock.recv_from(&mut buf) {
                if src.ip() != self.peer || n != 18 {
                    continue;
                }
                if std::ptr::eq(sock, &self.socket) && buf.starts_with(b"ULTOR?") {
                    buf[5] = b'!';
                    let _ = self.socket.send_to(&buf[..n], src);
                } else if buf.starts_with(b"ULTOR!") && src.port() == 37409 {
                    if let Some((key, start)) = &self.probe {
                        if key.as_bytes()[6..] == buf[6..n] {
                            writeln!(pipe, "LAN ok {}", start.elapsed().as_millis())?;
                            self.probe = None;
                        }
                    }
                }
            }
        }
        if self
            .probe
            .as_ref()
            .is_some_and(|(_, t)| t.elapsed().as_secs() >= 5)
        {
            writeln!(pipe, "LAN failed")?;
            self.probe = None
        }
        Ok(())
    }
}
fn session(pipe: &mut File) -> Result<(), String> {
    let mut line = String::new();
    BufReader::new((&mut *pipe).take(16384))
        .read_line(&mut line)
        .map_err(|_| "ipc")?;
    let req: Request = serde_json::from_str(&line).map_err(|_| "ipc")?;
    let args = req.arguments()?;
    let remove = req.mode == "remove";
    game::deploy(&req.game, remove, req.binding)?;
    if remove {
        return Ok(());
    }
    let _ = writeln!(pipe, "Hook installed");
    let folder = env::current_exe()
        .map_err(|_| "runtime")?
        .parent()
        .unwrap()
        .to_owned();
    let mut child = Command::new(folder.join("ultor-tunnel.exe"))
        .current_dir(&folder)
        .args(args)
        .creation_flags(0x08000000)
        .stdin(Stdio::piped())
        .stdout(Stdio::piped())
        .stderr(Stdio::piped())
        .spawn()
        .map_err(|_| "runtime")?;
    let mut input = child.stdin.take().unwrap();
    for v in &req.credentials {
        writeln!(input, "{v}").map_err(|_| "runtime")?;
    }
    let (tx, rx) = mpsc::sync_channel(256);
    let readers: [Box<dyn Read + Send>; 2] = [
        Box::new(child.stdout.take().unwrap()),
        Box::new(child.stderr.take().unwrap()),
    ];
    for (index, reader) in readers.into_iter().enumerate() {
        let tx = tx.clone();
        thread::spawn(move || {
            for line in BufReader::new(reader).lines().map_while(Result::ok) {
                if tx.send((index, line)).is_err() {
                    break;
                }
            }
        });
    }
    drop(tx);
    let side = if req.host() { 1 } else { 2 };
    let mut diag = None;
    let mut rules = false;
    let mut error = None;
    'active: loop {
        let mut test = false;
        match ipc::pending(pipe) {
            Err(_) => break,
            Ok(0) => {}
            Ok(_) => {
                let mut cmd = [0];
                if pipe.read_exact(&mut cmd).is_err() || cmd[0] != b'T' {
                    break;
                }
                test = true;
            }
        }
        if let Some(d) = &mut diag {
            let d: &mut Diagnostics = d;
            if d.step(test, pipe).is_err() {
                let _ = writeln!(pipe, "LAN failed");
            }
        } else if test {
            let _ = writeln!(pipe, "LAN failed");
        }
        match rx.recv_timeout(Duration::from_millis(5)) {
            Ok((1, line)) => {
                let reason = if line.starts_with("Room missing") {
                    "missing"
                } else if line.starts_with("Room expired") {
                    "expired"
                } else if line.contains("LobbyAlreadyExists") {
                    "collision"
                } else if line.starts_with("Room") {
                    "lobby"
                } else if line.contains("adapter") || line.contains("Adapter") {
                    "adapter"
                } else if line.contains("Choose host") {
                    "role"
                } else if line.contains("friend's EOS") {
                    "invite"
                } else if line.contains("Another SR2") {
                    "busy"
                } else {
                    "eos"
                };
                error = Some(reason);
            }
            Ok((_, line)) => {
                if line.starts_with("SR2 EOS adapter:") {
                    rules = true;
                    let ok = firewall(&req.game, side, false);
                    diag = Diagnostics::new(side).ok();
                    let _ = writeln!(pipe, "Firewall {}", if ok { "ok" } else { "failed" });
                }
                if writeln!(pipe, "{line}").is_err() {
                    break 'active;
                }
            }
            Err(mpsc::RecvTimeoutError::Timeout) => {}
            Err(mpsc::RecvTimeoutError::Disconnected) => {
                error = Some(error.unwrap_or("closed"));
                break;
            }
        }
    }
    drop(input);
    drop(rx);
    let deadline = Instant::now() + Duration::from_secs(3);
    while Instant::now() < deadline && !matches!(child.try_wait(), Ok(Some(_))) {
        thread::sleep(Duration::from_millis(50))
    }
    if !matches!(child.try_wait(), Ok(Some(_))) {
        let _ = child.kill();
        let _ = child.wait();
    }
    if rules {
        firewall(&req.game, side, true);
    }
    if let Some(reason) = error {
        return Err(reason.into());
    }
    Ok(())
}
fn main() {
    let args = env::args().collect::<Vec<_>>();
    if args.len() == 2 && args[1] == "--broker" {
        let code = ipc::broker().unwrap_or_else(|_| {
            eprintln!("elevation");
            1
        });
        std::process::exit(code);
    }
    if args.len() == 4
        && args[1] == "--session"
        && unsafe { windows_sys::Win32::UI::Shell::IsUserAnAdmin() } != 0
    {
        if let Ok(mut pipe) = ipc::client(&args[2], args[3].parse().unwrap_or(0)) {
            match session(&mut pipe) {
                Ok(()) => return,
                Err(reason) => {
                    let _ = writeln!(pipe, "Error {reason}");
                }
            }
        }
    }
    std::process::exit(1)
}
