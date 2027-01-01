#!/bin/bash
set -euo pipefail
mkdir "$1/unpacked"
cd "$1/unpacked"
tar -xzf "$2"
for binary in bin/GacPass bin/gacpass-bridge; do
    deps=$(ldd "$binary")
    echo "$deps"
    if grep -E 'not found|lib(ssl|crypto|uring)\.so' <<<"$deps"; then exit 1; fi
    minimum=$(readelf -V "$binary" | grep -oE 'GLIBC_[0-9.]+' | sort -Vu | tail -1)
    echo "$binary requires $minimum"
done
export XDG_RUNTIME_DIR="$1/runtime" WAYLAND_DISPLAY=gacpass-test
mkdir -m700 "$XDG_RUNTIME_DIR"
weston --backend=headless-backend.so --socket="$WAYLAND_DISPLAY" --idle-time=0 >weston.log 2>&1 &
compositor=$!
cleanup() {
    if [[ -n "${pid:-}" ]] && kill -0 "$pid" 2>/dev/null; then kill "$pid"; fi
    if kill -0 "$compositor" 2>/dev/null; then kill "$compositor"; fi
}
trap cleanup EXIT
for i in {1..100}; do
    if [[ -S "$XDG_RUNTIME_DIR/$WAYLAND_DISPLAY" ]]; then break; fi
    sleep .1
done
if [[ ! -S "$XDG_RUNTIME_DIR/$WAYLAND_DISPLAY" ]]; then
    tail -30 weston.log
    exit 1
fi
WAYLAND_DEBUG=client bin/GacPass 2>wayland.log &
pid=$!
sleep 6
if ! kill -0 "$pid" || ! grep -Eq 'wl_surface[@#][0-9]+\.attach\(wl_buffer' wayland.log; then
    tail -30 wayland.log
    exit 1
fi
kill "$pid"
wait "$pid" || test "$?" = 143
unset pid
echo "GacPass submitted a Wayland buffer"
