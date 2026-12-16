#!/bin/sh
# From the repository root after npm run build. Requires Chromium, Python 3 and Node 24.
set -eu
profile=$(mktemp -d)
port=41332
python3 -m http.server "$port" --bind 127.0.0.1 --directory apps/launcher/dist >"$profile/http.log" 2>&1 &
server=$!
"${CHROMIUM:-chromium}" --headless --no-first-run --no-default-browser-check --disable-background-networking --disable-gpu --remote-debugging-port=0 --user-data-dir="$profile" about:blank >"$profile/chrome.log" 2>&1 &
browser=$!
cleanup() {
    kill "$server" "$browser" 2>/dev/null || true
    wait "$server" "$browser" 2>/dev/null || true
    # Chromium helpers can finish flushing the temporary profile after browser exit.
    rm -rf "$profile" 2>/dev/null || { sleep 1; rm -rf "$profile"; }
}
trap cleanup EXIT
for i in $(seq 1 350); do
    if test -s "$profile/DevToolsActivePort"; then break; fi
    sleep 0.1
done
if ! kill -0 "$server" || ! kill -0 "$browser" || ! test -s "$profile/DevToolsActivePort"; then
    cat "$profile/http.log" "$profile/chrome.log" >&2
    exit 1
fi
node tests/tauri-ui.mjs "$(head -1 "$profile/DevToolsActivePort")" "$port"
