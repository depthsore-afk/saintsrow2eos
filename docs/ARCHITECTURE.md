# Runtime and verification

- `apps/launcher` holds the Tauri v2 shell, React interface and local settings. It looks for the saved executable, Steam and GOG registry data, Steam libraryfolders.vdf and common directories. A manual selection must point to a local x86 SR2_pc.exe. Run the launcher normally so the game and WebView2 keep user permissions.
- `native/worker` embeds the x86 hook and fallback loader. A normal broker starts the network worker through Windows UAC. A single local named pipe checks process IDs and the broker image path. The worker revalidates the request and runs the adjacent tunnel. EOS client values travel via pipes. Do not mix binaries from other installs or grant elevation to an unverified download.
- `native/sr2-hook` handles game-side LAN discovery. The worker recognizes both legacy hook hashes and records a checksum on subsequent installs. It leaves unknown files alone. On a clean install it adds the bundled ASI loader only if no conflicting DLL is present. Juiced's Multiplayer/FixNetworkBinding edit is opt-in and backed up. The optional existing guest override in SR2-EOS-LAN.ini is retained.
- `native/tunnel` uses Connect Device ID, with bounded login retries and renewal. A random 12-character invitation yields separately hashed lobby and socket identifiers. EOS discovery uses a publicly advertised two-member lobby with host migration off. Another client could occupy the public slot. Create a fresh room if necessary. The code itself is never a lobby attribute. The P2P loop checks the peer and socket and verifies a heartbeat before game launch. Lobby membership alone cannot start the game.
- The Wintun path still admits IPv4 UDP and ICMP from the expected tunnel source to its peer or approved broadcasts. It carries no default route. The adapter uses 10.203.72.1 and 10.203.72.2 on a /30 network. The worker requests inbound game UDP and diagnostic UDP port 37409 only on this adapter from the opposite peer. Persistent rules are removed on normal teardown and refreshed on next use of the same role after interruption. An explicit block or group policy can still take precedence.
- Diagnostics report local EOS route events, game and module status, firewall setup, sent/received/dropped packets and a nonce-checked UDP broadcast round trip. Counts include diagnostic traffic. Ping depends on the route and internet connection.

## Two-PC release gate

Use separate Windows machines and real Steam and GOG copies. Do not run this checklist against a live campaign.

1. Check a fresh installation, a custom library path and an existing Juiced/DXVK install. Confirm the old files survive. Cancel UAC once and retry.
2. With the restricted deployment on both machines, create and join by room code, then swap roles. Check invalid codes, a host leaving and a second session. Confirm direct and relayed routes where available.
3. Check the live module, adapter and firewall status. Run the LAN test both ways, create a LAN campaign and verify a playable join and bidirectional counters. Briefly interrupt the network and verify reconnection or a clear error.
4. Disconnect, close both launchers, confirm worker exit, adapter and rule cleanup and hook removal. Recheck the game and other mods. Repeat for installed and portable editions.

Automated checks do not establish real EOS policy access, compatibility with every ASI loader, UAC behavior across accounts or in-game latency.
