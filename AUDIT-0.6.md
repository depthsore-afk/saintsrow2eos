# Launcher review · 0.6.0

The visible UI uses Windows Presentation Foundation (.NET Framework 4.8, x64). The window loads an embedded XAML resource. User input and imported files are never used as markup. The native controller is loaded from the packaged runtime directory by absolute path with restricted dependency search. The native settings validation, masked secret field, atomic save, validated player ID, two-handle child inheritance list and graceful stop path are retained. User IDs are the only values copied by the copy-code action.

Closing the window during a session requests cancellation and waits for bridge exit. UI refresh runs during a pending operation. Decorative motion respects the Windows client-area animation setting. Configuration files still contain local game-client credentials, and the elevated launcher must be installed in a directory writable only by trusted users.

Cross-build checks: managed entry point and native controller compiled with warnings as errors; embedded XAML and named UI elements inspected; native entry points inspected; archive read back and v0.5.0 network binaries compared byte-for-byte. This review did not execute WPF on Windows, audit Microsoft's framework or the proprietary EOS runtime, or measure live gameplay.
