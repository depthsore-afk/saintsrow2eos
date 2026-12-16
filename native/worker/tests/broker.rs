// Exercise the actual IPC handshake on elevated Windows CI without a game, network, or changes to the system.
use std::{
    io::Write,
    process::{Command, Stdio},
    thread,
    time::{Duration, Instant},
};
#[test]
fn round_trip_worker_error() {
    if unsafe { windows_sys::Win32::UI::Shell::IsUserAnAdmin() } == 0 {
        return;
    }
    let mut process = Command::new(env!("CARGO_BIN_EXE_ultor-worker"))
        .arg("--broker")
        .stdin(Stdio::piped())
        .stdout(Stdio::piped())
        .spawn()
        .unwrap();
    let mut input = process.stdin.take().unwrap();
    input.write_all(b"{\"mode\":\"remove\",\"game\":\"not-a-game\",\"binding\":false,\"invite\":\"\",\"credentials\":[]}\n").unwrap();
    let until = Instant::now() + Duration::from_secs(20);
    while process.try_wait().unwrap().is_none() {
        if Instant::now() > until {
            let _ = process.kill();
            panic!("IPC timed out");
        }
        thread::sleep(Duration::from_millis(50));
    }
    let output = process.wait_with_output().unwrap();
    assert!(!output.status.success());
    assert_eq!(
        String::from_utf8(output.stdout).unwrap().trim(),
        "Error game"
    );
}
