# Saints Row 2 EOS LAN Companion • Windows x64 prototype

## Tauri companion for Windows x64

[Companion ZIP](SR2-EOS-Companion-Tauri.zip) · [LAN mod ZIP](SR2-EOS-LAN-Mod.zip) · [Russian setup guide](src/tauri/QUICKSTART_RU.md) · [Multiplayer fixes and tests](MULTIPLAYER-AUDIT.md)

Update both PCs for two-way connection checks. Extract to a new folder and import your working eos.ini. Keep your existing ASI loader and DXVK setup. The older WPF package below is separate.

## Windows launcher · 0.7.0

Extract the entire ZIP into a private folder and open **SR2-Companion.exe**. The Russian desktop interface uses the Fluent theme in .NET 10 WPF. The Windows x64 runtime ships under `runtime/desktop`. To upgrade alongside a working installation, import your existing eos.ini at first launch. Keep the companion open during play.

Build the desktop files with `dotnet publish src/desktop/Desktop.csproj -c Release -o package/runtime/desktop`. From an x64 Visual Studio developer prompt in src/ui, use `rc /c65001 app.rc`, then build the controller with `cl /utf-8 /std:c11 /O2 /LD /DCOMPANION_DESKTOP ui.c app.res /link /OUT:controller.dll /MANIFEST:NO user32.lib gdi32.lib comctl32.lib comdlg32.lib`. Build the top-level executable with `cl /utf-8 /O2 launcher.c app.res /link /SUBSYSTEM:WINDOWS /MANIFEST:NO /OUT:SR2-Companion.exe user32.lib`. Place controller.dll in package/runtime alongside the existing bridge.

## Guided launcher (0.4.0)

Open the launcher and choose your existing eos.ini if prompted. Copy your automatically retrieved player code, exchange codes, then choose host or guest. Advanced EOS fields are under the settings menu.

## Version 0.3.0
Extract into a new folder. Copy your existing eos.ini into runtime and open SR2-Companion.exe at the top level. The release includes the runtime DLLs. Run the CLI or LAN diagnostic from runtime. For in-place upgrades the launcher also reads a pre-existing top-level eos.ini. Source and build instructions are available in this repository.


Run one copy on each PC. The companion signs each machine into Epic Online Services Connect with a device ID, pairs the two product user IDs over EOS P2P, and carries IPv4 LAN traffic through a temporary Wintun adapter. Saints Row 2 still hosts and joins through its LAN co-op menu. The companion runs alongside the Steam or GOG game and Juiced Patch. Both players need compatible game content and mods.

## Russian Windows interface

[Download the Windows x64 package](https://raw.githubusercontent.com/depthsore-afk/saintsrow2eos/main/SR2-EOS-Companion.zip) · [Инструкция на русском](README_RU.md)

Extract the ZIP and run **SR2-Companion.exe**. Keep the existing eos.ini and Epic runtime DLL in the same folder when upgrading. On a fresh installation, the settings dialog creates eos.ini. To configure the CLI manually, copy eos.example.ini to eos.ini first.

## One-time setup

1. One player creates an EOS product in the [Epic Developer Portal](https://dev.epicgames.com/portal/). Use the same product, sandbox and deployment on both PCs. Under Product Settings, configure a **game client** and a non-trusted client policy with access to Connect device-ID authentication, user creation and P2P. Use a deployment available to this client. [Client policies](https://dev.epicgames.com/docs/epic-online-services/eos-client-credentials)
2. Enter that product's ProductId, SandboxId, DeploymentId, ClientId and ClientSecret into eos.ini on each PC. Use the game client's credentials. Keep admin or trusted-server credentials out of this file.
3. Download Epic’s **EOS SDK for C** from the [developer portal](https://dev.epicgames.com/portal/). Copy SDK/Bin/EOSSDK-Win64-Shipping.dll into the extracted companion folder on each PC. This build uses SDK 1.20.1.2 headers. The ZIP includes the x64 Wintun runtime and the companion executable. Keep this folder outside the game directory.
4. Open an administrator PowerShell window using your own Windows account. Change to the companion folder on each PC and run the following command. Exchange the printed **player IDs** privately. These are EOS product user IDs generated for this product and Windows user.

       .\sr2-eos.exe id

## Play

On the hosting PC, substitute the joining player's ID:

    .\sr2-eos.exe host FRIEND_ID

On the joining PC, substitute the hosting player's ID:

    .\sr2-eos.exe join FRIEND_ID

Wait for **Peer connected** on both PCs. Launch the game normally on each PC. The host starts a LAN game under Co-op Campaign and the friend browses LAN games and joins. Leave each companion running during gameplay. Ctrl+C closes the connection and removes the temporary adapter. Start the bridge before the game each session. If using Juiced Patch, check that Multiplayer / FixNetworkBinding is enabled in juiced.ini.

## Connection checks

- **Waiting for friend** means no compatible EOS heartbeat has arrived. Verify the IDs were exchanged in both directions, the deployment values match, and each player selected a different role. EOS can use a direct connection or Epic's relay fallback.
- **Peer connected, empty game browser** means the EOS control traffic arrived. In a separate PowerShell on each PC, run the included broadcast test with the bridge windows still open. Start the host test first, then the join test within 15 seconds. If your Windows script policy blocks the downloaded script, review its contents and use Unblock-File on that file if permitted.

      .\lan-test.ps1 host
      .\lan-test.ps1 join

  A PASS on the joining PC confirms that a directed LAN broadcast and its reply crossed EOS. The bridge counters count forwarded IP packets separately from heartbeats. If the test passes but the game search leaves counters unchanged, the game may be sending on a different adapter. Restart the game after the bridge comes up, check FixNetworkBinding, and disconnect unused VPNs. Keep the internet adapter connected. The tunnel uses 10.203.72.0/30 and requires that range to be free on both PCs.
- **Windows Firewall** still applies on the SR2 EOS adapter. If inbound game traffic is blocked, add an inbound UDP allow rule scoped to the game executable, the SR2 EOS interface and the friend's tunnel IP. For the diagnostic on the host, permit inbound UDP port 37409 on that interface from 10.203.72.2 while testing. The tunnel accepts IPv4 UDP and ICMP from the selected peer, including UDP to other applications listening on the virtual adapter. Pair with someone you trust.
- **Error 5 creating the adapter** usually means Windows needs administrator rights. Launch the companion from an elevated terminal under the same Windows account used to print the player ID.
- The prototype has been cross-compiled for Windows and its IPv4 packet filter tested. Live EOS login, Windows adapter behavior and Steam-to-GOG gameplay require two-PC verification.

## Build from source

In an x64 Native Tools Command Prompt for Visual Studio 2022, set EOS_SDK to Epic's SDK directory (containing Include and Lib), and WINTUN_INCLUDE to the include directory from [Wintun 0.14.1](https://www.wintun.net/). Run from the source directory:

    cl /nologo /std:c11 /O2 /W4 /I"%EOS_SDK%\Include" /I"%WINTUN_INCLUDE%" bridge.c tunnel.c /Fe:sr2-eos.exe /link /LIBPATH:"%EOS_SDK%\Lib" EOSSDK-Win64-Shipping.lib iphlpapi.lib ws2_32.lib winmm.lib

Build packet-test.c separately with a C11 compiler and run it to verify the packet filter. Wintun's binary license is included. This is an independent companion.


To rebuild the graphical launcher with Visual Studio, open an x64 Native Tools Command Prompt in src/ui and run:

    rc /c65001 app.rc
    cl /utf-8 /std:c11 /O2 /W4 ui.c app.res /Fe:SR2-Companion.exe /link /SUBSYSTEM:WINDOWS /MANIFEST:NO user32.lib gdi32.lib comctl32.lib comdlg32.lib

The resource embeds the elevation and visual styles manifest. Ship the launcher alongside the matching console executable.
