# Companion 0.5.0 targeted review

Reviewed the first-party launcher, bridge, packet filters, reassembly and game add-on's send path. Vendor binaries were outside scope.

- Limited child process handle inheritance to the input and output pipes. The previous call could pass unrelated inheritable handles held by the elevated launcher.
- Restricted tunneled IPv4 to standard 20-byte headers. The previous filter checked endpoint addresses but admitted routing options unnecessary for the supported UDP and ICMP traffic.
- Cleared a stale connection title on a close notification and stale route text on disconnect.
- The paired user can send UDP to listeners on the virtual adapter. Pair with a trusted friend. EOS configuration is stored locally in plaintext; use game-client credentials.
- The launcher and bridge run elevated for virtual adapter setup. Keep the installation in a directory writable only by trusted users.

Verification: x64 cross-build; SDK exports checked; packet acceptance, rejection and round-trip tests (20–1500 bytes). Live Windows UI, two-PC gameplay and Internet latency require separate validation.
