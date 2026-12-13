#!/bin/sh
# The Wayland host under a headless Weston: starts Weston with its headless
# backend, runs the smoke program given as $1 against it with
# GUI_FORMS_LINUX_HOST=wayland and no DISPLAY (an X11 fallback cannot pass),
# and requires the program's capture to be saved.
#
#   sh tests/wayland_host_smoke.sh <gui_forms_wayland_host_smoke>
#
# Without weston, or when Weston does not come up, one JSON line says the
# case was not exercised and why, and the script exits 0: CI images without
# Weston skip it. Weston's own decorations are none (it offers no
# xdg-decoration), so the client-side title strip is drawn too.
set -u

smoke=$1
runtime=$(mktemp -d)
chmod 700 "$runtime"
log="$runtime/weston.log"
socket=gui-forms-wayland-smoke
capture="$runtime/capture.png"

not_exercised() {
    printf '{"probe":"wayland_host","case":"not exercised","reason":"%s"}\n' "$1"
    if [ -f "$log" ]; then tail -n 20 "$log"; fi
}

if ! command -v weston > /dev/null 2>&1; then
    not_exercised "weston is not installed"
    rm -rf "$runtime"
    exit 0
fi

# A test cache whose Linux host was built without Wayland
# (GUI_FORMS_ENABLE_WAYLAND_HOST off, or its packages missing) has no
# Wayland host to exercise: its capabilities' name is not in the binary.
if ! grep -q 'linux-wayland' "$smoke"; then
    not_exercised "the Linux host was built without Wayland"
    rm -rf "$runtime"
    exit 0
fi

env -u DISPLAY -u WAYLAND_DISPLAY XDG_RUNTIME_DIR="$runtime" \
    weston --backend=headless --renderer=pixman --socket="$socket" --idle-time=0 \
    --width=1024 --height=768 --log="$log" &
weston_pid=$!

attempt=0
while [ $attempt -lt 100 ]; do
    if [ -S "$runtime/$socket" ]; then break; fi
    if ! kill -0 "$weston_pid" 2> /dev/null; then break; fi
    attempt=$((attempt + 1))
    sleep 0.1
done

status=0
if [ ! -S "$runtime/$socket" ]; then
    not_exercised "weston did not open its socket"
else
    printf '{"probe":"wayland_host","case":"exercised","weston":"%s"}\n' "$(weston --version 2>&1 | head -n 1)"
    env -u DISPLAY WAYLAND_DISPLAY="$socket" XDG_RUNTIME_DIR="$runtime" GUI_FORMS_LINUX_HOST=wayland \
        timeout 30 "$smoke" "$capture"
    status=$?
    if [ $status -eq 0 ] && [ ! -s "$capture" ]; then
        printf '{"probe":"wayland_host","failure":"exit 0 without a capture"}\n'
        status=1
    fi
    if [ $status -ne 0 ]; then tail -n 40 "$log"; fi
fi

kill "$weston_pid" 2> /dev/null
wait "$weston_pid" 2> /dev/null
rm -rf "$runtime"
exit $status
