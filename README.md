<div align="center">
  <img src="apps/launcher/public/favicon.png" width="56" alt="">
  <h1>Ultor Relay</h1>
  <p><strong>Saints Row 2 co-op for Steam and GOG</strong><br>One room code connects two Windows PCs for a LAN campaign over the internet.</p>
  <p><strong>English</strong> &nbsp;|&nbsp; <a href="README_RU.md">Русский</a></p>
  <p>
    <img alt="Windows x64" src="https://img.shields.io/badge/Windows-x64-2366B1?style=flat-square">
    <a href="https://www.rust-lang.org/"><img alt="Rust" src="https://img.shields.io/badge/Rust-native-34363A?style=flat-square&amp;logo=rust"></a>
    <a href="https://v2.tauri.app/"><img alt="Tauri 2" src="https://img.shields.io/badge/Tauri-v2-116B7B?style=flat-square&amp;logo=tauri&amp;logoColor=white"></a>
    <a href="https://github.com/depthsore-afk/ultor-relay/releases/latest"><img alt="Release channel" src="https://img.shields.io/badge/Release-Windows-374151?style=flat-square&amp;logo=github"></a>
    <a href="#license"><img alt="License unspecified" src="https://img.shields.io/badge/License-unspecified-686D76?style=flat-square"></a>
  </p>
  <a href="https://github.com/depthsore-afk/ultor-relay/releases/latest"><img alt="Download Ultor Relay for Windows" src="https://img.shields.io/badge/Download_for_Windows-202328?style=for-the-badge&amp;logo=github&amp;logoColor=white"></a>
  <p><a href="https://github.com/depthsore-afk/ultor-relay/actions/workflows/ci.yml?query=branch%3Amain+event%3Apush">Test builds</a> &nbsp;·&nbsp; <a href="docs/TROUBLESHOOTING.md">Help</a> &nbsp;·&nbsp; <a href="docs/BUILDING.md">Build from source</a></p>
</div>

> **Testing before the first release?** Open **Test builds**, select a successful run on main and download **Ultor-Relay** under **Artifacts**. GitHub requires sign-in. The download button will work after the first stable release.

## Quick start

Both players need 64-bit Windows, their own copy of Saints Row 2 and the same version of Ultor Relay. Either player can host.

1. **Download and launch.** Close the game. Run **Setup** or extract **Portable** in full and open **Ultor-Relay.exe**. If the launcher asks, select `SR2_pc.exe`.
2. **Share one code.** Choose **Create a room** and send the code privately. Your friend pastes it and selects **Join**. Approve the Windows prompt for the network worker.
3. **Play.** The game opens once connected. If automatic launch is off, click **Play**. Keep the launcher open. In **Co-op Campaign → LAN**, the host creates a game and the guest refreshes the list and joins.

**Empty game list?** Open **Diagnostics** on both PCs. Check that the hook is loaded, then run **Test LAN broadcast**. [Troubleshooting and removal →](docs/TROUBLESHOOTING.md)

## How it works

The launcher finds the game, installs the LAN hook and pairs the two players through an Epic Online Services lobby. Game traffic uses a separate peer connection.

```mermaid
flowchart LR
  A["Saints Row 2 · Host"] <--> B["Wintun"]
  B <-->|"EOS P2P"| C["Wintun"]
  C <--> D["Saints Row 2 · Guest"]
```

EOS tries a direct path and can use a relay when required by either network. **Diagnostics** shows the local route and live round-trip time. The manual LAN test checks the virtual adapters separately. [Transport and security details →](docs/ARCHITECTURE.md)

## License

No license has been declared for the project source. Bundled components retain their [individual licenses and terms](THIRD_PARTY_NOTICES.md). Ultor Relay is an independent community project. No game files are included.
