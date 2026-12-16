# Building Ultor Relay

Use Windows x64, PowerShell 7, Git, Visual Studio 2022 Build Tools (Desktop development with C++, x86 and x64 MSVC, C++ redistributable files, Windows SDK), stable Rust MSVC, Node 24 and WebView2. Run these commands in a normal user terminal from a clean checkout. Stop if any command fails.

```powershell
$env:ULTOR_PACKAGE = '1'
./third_party/stage.ps1
cargo test --release --locked --manifest-path native/worker/Cargo.toml
cargo build --release --locked --manifest-path native/worker/Cargo.toml
Copy-Item native/worker/target/release/ultor-worker.exe apps/launcher/src-tauri/runtime -Force
Set-Location apps/launcher
npm ci
npm run build
Set-Location src-tauri
cargo check --release --locked --features custom-protocol
cargo test --release --locked --features custom-protocol
cargo build --release --locked --features custom-protocol
Set-Location ..
npx --no-install tauri bundle --bundles nsis
```

The installer is under `apps/launcher/src-tauri/target/release/bundle/nsis`. For a portable build copy `target/release/ultor-relay.exe` and the staged `runtime` directory beside one another. Keep the directory intact. The staging script checks Microsoft signatures on the x64 VC++ runtime files required by EOS and the worker. Use a Visual Studio license that permits redistribution. Portable requires an installed WebView2 runtime. Setup bundles the Microsoft bootstrapper and may need internet for WebView2. CI builds both variants from the same executable. Local development without staging can type-check the worker but cannot deploy a hook.

## Configuration for contributors

Pull requests and forks build without embedded credentials. Pushes to [the upstream main branch](https://github.com/depthsore-afk/ultor-relay/actions/workflows/ci.yml) receive the five client settings only during the trusted Rust build. A main push creates two separate Windows artifacts without publishing a tag or release. For a private test, copy `docs/eos.example.ini` outside the repo as `eos.ini` and fill it locally using a **non-trusted client**. Both peers must use the same product, sandbox and deployment. Grant only Connect Device ID, P2P and the Lobby actions needed to create, find, join, leave and destroy a room. No Epic account login or trusted server privileges are required. A deployment without Lobbies can use two-ID mode for compatibility.

Open **Settings → Developer settings → Import eos.ini**. A successful Device ID login saves the override under `%LOCALAPPDATA%\Ultor Relay\developer`. Reset removes it. Preview settings in the parent directory are ignored so that existing testers start with the bundled client. Without a complete embedded client, developer builds also check `runtime/eos.ini`. Never ship a local INI. Do not paste credentials in issues, logs or chat.

## Releases

1. Review the branch, the pinned SDK revision and hashes in `third_party/stage.ps1`, redistribution rights, and the [two-PC checks](ARCHITECTURE.md). Update package versions together before tagging. Only publish reviewed commits on main.
2. Set five repository Actions secrets in GitHub settings. Their names are `EOS_PRODUCT_ID`, `EOS_SANDBOX_ID`, `EOS_DEPLOYMENT_ID`, `EOS_CLIENT_ID` and `EOS_CLIENT_SECRET`. Use an untrusted public game client. Any value embedded in a distributed executable is recoverable. Never use server credentials.
3. Commit bilingual notes in `docs/releases/vX.Y.Z.md`. Wait for the upstream main build to pass, then push the matching version tag at that exact commit. The tag workflow verifies the successful main run and both artifact digests. It attaches `Ultor-Relay-Setup-x64.exe` and `Ultor-Relay-Portable-x64.zip` directly and adds SHA-256 checksums to the notes. Beta tags such as `v1.1.0-beta.1` create prereleases. The release job does not receive EOS credentials. The app is unsigned unless signing is configured independently.

## Tests

Trusted builds run the packaged launcher with `--verify-eos` on a fresh Windows runner. This performs a live Connect Device ID login, which may register a new test user. It returns an exit code without logging the player ID or credentials. Check the job result before testing a downloaded artifact. Failure blocks publication. Verify lobby permissions and live co-op on two PCs separately.

Windows jobs run the Rust suites, compile x86 and x64 binaries, check package contents and open the packaged application through its first frontend status update. The broker test exercises local IPC on elevated CI runners only. Linux jobs compile and run packet, handshake, discovery and simulated bridge and lobby tests. For local simulation supply the pinned SDK include directory.

```sh
EOS_INCLUDE=/path/to/eos_sdk/include sh tests/bridge-sim/run.sh
# After npm ci and npm run build under apps/launcher, from the repo root with Chromium and Node 24
sh tests/tauri-ui.sh
```
