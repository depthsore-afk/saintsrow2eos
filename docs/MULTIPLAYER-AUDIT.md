# Tauri multiplayer reliability review

The Tauri UI starts the bundled Windows x64 bridge. The bridge signs in with EOS Connect Device ID and pairs two Product User IDs on socket `SR2LanV1`. The bridge does not use Epic Account Services Auth, EOS Lobbies or EOS Sessions. In-game matchmaking runs through Saints Row 2 LAN co-op. The companion cannot tell whether the game loaded the ASI or accepted the join.

## Changes and failure modes

| Area | Failure | Correction |
| --- | --- | --- |
| Settings | The UI accepted BOM-prefixed text or duplicate fields that Windows could read differently. It loaded an entire file before checking size. | Limit input to 64 KiB, handle UTF-8 BOM and UTF-16LE, reject NULs, duplicates and invalid values, then give the bridge a canonical five-key INI. |
| Import | A failed sign-in, missing executable or cancellation could replace working settings and lose the displayed identity. | Stage the candidate under runtime, check the player ID and process exit, then rename it into place. Drop the temporary directory otherwise. Existing files are left untouched on ordinary startup. |
| SDK startup and identity | Missing Connect or P2P interfaces could be dereferenced. A missing, invalid or changed ID could replace the current one. | Check required interfaces, validate the ID and reject identity changes. Normalize invite code case. |
| Connect | Temporary failures aborted device creation, sign-in or refresh. An SDK retry notification was treated as final. | Respect pending callbacks, allow up to four retries with backoff inside one 90-second deadline, retry login after a transient CreateUser failure, and keep only one refresh in flight. |
| Expired login | A P2P invalid-auth response could terminate the session during refresh. | Wait for the active refresh or start one bounded re-login. Stop on repeated unauthorized responses. |
| Peer readiness | One delayed or repeated hello could show a connection on one PC. Ordinary one-way IP traffic could keep that state alive. | Updated clients require an echo of a recent outstanding probe. Discard duplicates and reset probes on loss. Keep the five-byte legacy fallback for older peers, which cannot verify an echo. |
| Recovery | A stalled attempt could reset before reading valid replies. Failed accepts were left pending. Offline transitions could leave callbacks unbound. | Drain queued replies first, reschedule temporary accept failures, rebind callbacks during recovery and check every notification handle. Reset after 12 seconds without confirmation. Retry stalled attempts after 45 seconds. |
| LAN forwarding | A bad or late second fragment could leave old data pending. Fatal send, adapter write or wait errors could look like ordinary packet loss or cause a tight loop. | Invalidate unmatched and expired fragments, distinguish congestion from permanent failures, validate the wait handle and report errors. Preserve UDP, ICMP and existing tunnel address filtering. |
| Adapter lifetime | Two bridge instances in one Windows session could create competing routes. Wintun was left loaded after teardown. | Hold a per-session named mutex while the adapter exists and release the session, adapter, DLL and mutex on exit. |
| Discovery | Only the exact adapter name matched. The installer skipped a common GOG Galaxy folder. | Match the preferred /30 tunnel address and exact name or numeric suffix. Reject ambiguous matches. Check both Program Files locations. Preserve the guest alias and existing DXVK files. |
| Supervision | React timers could pause cleanup while minimized. A hung bridge could leave the UI busy indefinitely. Progress could obscure the actual error. | Monitor from Rust, bound output draining, retain stderr separately and distinguish cancellation, exit and timeout. Allow 120 seconds for startup, 45 seconds without periodic health output and three seconds for graceful stop. |
| React | Late polls could replace a new action, a poll failure could leave a stale message, and sign-in lacked a cancel action. | Ignore responses from earlier actions, retry the initial snapshot, clear recovered polling errors, allow sign-in cancellation and show role-specific guidance in Russian. |

## Reproducing checks

- On Windows, run `npm ci` and `npm run build` in `src/tauri`. In `src/tauri/src-tauri`, run `cargo check --release --features custom-protocol`, `cargo test --release --features custom-protocol` and `cargo build --release --features custom-protocol`. The Windows workflow packages the checked-in native bridge. Rebuild that binary separately after C changes using the SDK and Wintun headers as described in the README.
- The workflow runs `src/handshake-test.c`, `src/packet-test.c` and `mods/juiced-eos-lan/test.c` using C11 with undefined-behavior checks. It also checks that the packaged bridge loads with the SDK DLL and diagnoses absent settings, then opens and closes the WebView2 setup screen.
- On Linux with the official C SDK headers, run `EOS_INCLUDE=/path/to/SDK/Include sh tests/bridge-sim/run.sh`. This compiles the production callback and forwarding code against a simulated clock, network and adapter. The test deliberately provokes timeout and invalid-identity errors. It exchanges LAN traffic before and after a simulated outage and checks every packet size from the SDK limit through 1500 bytes.
- After the frontend build, run `sh tests/tauri-ui.sh` from the repository root with Node 24, Python 3 and headless Chromium on Linux. The browser checks used mocked Tauri commands. They exercised repeated host/guest actions, bridge failures, login cancellation, out-of-order polling, settings, animation and reduced motion.

## Live verification still needed

Use the same updated build on both PCs, the same EOS deployment, the current codes and opposite roles. Check the real adapter, discovery, join and gameplay with matching game content. Repeat after a temporary network outage. Test direct and relayed routes when available. The automated checks cannot establish real EOS credentials, NAT traversal, Windows firewall behavior, game compatibility or a ping improvement.
