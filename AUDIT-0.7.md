# Launcher review · 0.7.0

The package places the self-contained Windows Desktop runtime in a separate directory. The entry point starts a specific executable using an absolute path. The desktop process loads its controller from the runtime directory and restricts native library lookup. Use a private installation directory because the companion runs elevated for Wintun. EOS settings and player codes are never interpreted as XAML. Native validation still runs before a peer ID reaches the bridge command line.

The UI listens for controller updates, validates pasted IDs, rejects the local player's code even when its letter case differs, and honors Windows motion settings. The packaged bridge, EOS and Wintun binaries match 0.6.0 byte for byte. There was no gameplay latency benchmark.

Build and regression checks include Windows x64 cross-compilation, invite-code cases, and IPv4 and fragment tests with undefined-behavior checks. The ZIP was read back and checked for private eos.ini files. The NuGet advisory check reported no vulnerable project packages. This review covers the changed launcher paths and does not establish a security guarantee for the proprietary SDK, bundled runtime, or a two-PC game session.
