// The broker stays at normal integrity. Only the fixed sibling worker gets UAC.
// Credentials travel over a local single-use pipe after mutual PID verification.
use std::{
    env,
    fs::File,
    io::{self, BufRead, Read, Write},
    mem,
    os::windows::io::{AsRawHandle, FromRawHandle, OwnedHandle},
    ptr::null_mut,
    thread,
    time::{Duration, Instant},
};
use ultor_worker::{random_code, wide};
use windows_sys::{
    core::w,
    Win32::{
        Foundation::*,
        Storage::FileSystem::*,
        System::{Pipes::*, Threading::*},
        UI::Shell::*,
    },
};

fn name(token: &str) -> Vec<u16> {
    wide(format!(r"\\.\pipe\UltorRelay-{token}"))
}
fn error() -> io::Error {
    io::Error::last_os_error()
}
pub fn pending(pipe: &File) -> io::Result<u32> {
    let mut bytes = 0;
    unsafe {
        if PeekNamedPipe(
            pipe.as_raw_handle(),
            null_mut(),
            0,
            null_mut(),
            &mut bytes,
            null_mut(),
        ) == 0
        {
            return Err(error());
        }
    }
    Ok(bytes)
}
pub fn client(token: &str, pid: u32) -> io::Result<File> {
    if token.len() != 24 || !token.bytes().all(|b| b.is_ascii_alphanumeric()) {
        return Err(io::Error::other("address"));
    }
    unsafe {
        let raw = CreateFileW(
            name(token).as_ptr(),
            GENERIC_READ | GENERIC_WRITE,
            0,
            null_mut(),
            OPEN_EXISTING,
            SECURITY_SQOS_PRESENT | SECURITY_IDENTIFICATION,
            null_mut(),
        );
        if raw == INVALID_HANDLE_VALUE {
            return Err(error());
        }
        let file = File::from_raw_handle(raw);
        let mut server = 0;
        if GetNamedPipeServerProcessId(raw, &mut server) == 0 || server != pid {
            return Err(io::Error::other("pid"));
        }
        let process = OpenProcess(PROCESS_QUERY_LIMITED_INFORMATION, 0, pid);
        if process.is_null() {
            return Err(error());
        }
        let _guard = OwnedHandle::from_raw_handle(process);
        let mut path = [0u16; 32768];
        let mut n = path.len() as u32;
        if QueryFullProcessImageNameW(process, 0, path.as_mut_ptr(), &mut n) == 0
            || wide(env::current_exe()?)[..] != path[..=n as usize]
        {
            return Err(io::Error::other("image"));
        }
        Ok(file)
    }
}
pub fn broker() -> io::Result<i32> {
    let token = format!(
        "{}{}",
        random_code().map_err(io::Error::other)?,
        random_code().map_err(io::Error::other)?
    );
    let mut request = String::new();
    io::stdin().lock().take(16384).read_line(&mut request)?;
    if !request.ends_with('\n') {
        return Err(io::Error::other("request"));
    }
    let (mut pipe, process) = unsafe {
        let raw = CreateNamedPipeW(
            name(&token).as_ptr(),
            PIPE_ACCESS_DUPLEX | FILE_FLAG_FIRST_PIPE_INSTANCE,
            PIPE_REJECT_REMOTE_CLIENTS | PIPE_NOWAIT,
            1,
            32768,
            32768,
            0,
            null_mut(),
        );
        if raw == INVALID_HANDLE_VALUE {
            return Err(error());
        }
        let file = File::from_raw_handle(raw);
        let exe = env::current_exe()?;
        let path = wide(&exe);
        let cwd = wide(exe.parent().unwrap());
        let args = wide(format!("--session {token} {}", std::process::id()));
        let mut shell: SHELLEXECUTEINFOW = mem::zeroed();
        shell.cbSize = mem::size_of_val(&shell) as u32;
        shell.fMask = SEE_MASK_NOCLOSEPROCESS | SEE_MASK_NOASYNC;
        shell.lpVerb = w!("runas");
        shell.lpFile = path.as_ptr();
        shell.lpDirectory = cwd.as_ptr();
        shell.lpParameters = args.as_ptr();
        if ShellExecuteExW(&mut shell) == 0 || shell.hProcess.is_null() {
            return Err(error());
        }
        let process = OwnedHandle::from_raw_handle(shell.hProcess);
        let until = Instant::now() + Duration::from_secs(10);
        loop {
            if ConnectNamedPipe(raw, null_mut()) != 0 || GetLastError() == ERROR_PIPE_CONNECTED {
                break;
            }
            if Instant::now() > until || WaitForSingleObject(shell.hProcess, 30) == WAIT_OBJECT_0 {
                return Err(io::Error::other("startup"));
            }
        }
        let mut pid = 0;
        if GetNamedPipeClientProcessId(raw, &mut pid) == 0 || pid != GetProcessId(shell.hProcess) {
            return Err(io::Error::other("client"));
        }
        (file, process)
    };
    pipe.write_all(request.as_bytes())?;
    let (tx, rx) = std::sync::mpsc::channel();
    thread::spawn(move || {
        for line in io::stdin().lock().lines().map_while(Result::ok) {
            if line == "test" && tx.send(b'T').is_err() {
                return;
            }
        }
        let _ = tx.send(b'Q');
    });
    let mut buf = [0u8; 4096];
    let mut quit = false;
    loop {
        if let Ok(command) = rx.try_recv() {
            quit = command == b'Q';
            if pipe.write_all(&[command]).is_err() {
                break;
            }
        }
        match pending(&pipe) {
            Ok(0) => thread::sleep(Duration::from_millis(25)),
            Ok(_) => {
                let n = pipe.read(&mut buf)?;
                if n == 0 {
                    break;
                }
                io::stdout().write_all(&buf[..n])?;
                io::stdout().flush()?;
            }
            Err(_) => break,
        }
    }
    let mut code = 1;
    unsafe {
        WaitForSingleObject(process.as_raw_handle(), 2500);
        GetExitCodeProcess(process.as_raw_handle(), &mut code);
    }
    Ok(if quit { 0 } else { code as i32 })
}
