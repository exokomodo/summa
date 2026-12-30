#!/usr/bin/env bash
set -euo pipefail

SMOKE_ONLY=0
if [ "${1:-}" = "--smoke-only" ]; then
    SMOKE_ONLY=1
fi

if [ "${SMOKE_ONLY}" -eq 0 ]; then
    echo "=== [Linux Verify] Step 1: ASan + UBSan + LSan Full Test Suite ==="
    bazel test --config=asan //...
fi

echo "=== [Linux Verify] Step 2: Release Build (all targets & 11 GUI apps) ==="
bazel build --config=release //...

LVP_ICD="$(ls /usr/share/vulkan/icd.d/lvp_icd*.json 2>/dev/null | head -n 1 || true)"
if [ -n "${LVP_ICD}" ]; then
    export VK_ICD_FILENAMES="${LVP_ICD}"
    export VK_DRIVER_FILES="${LVP_ICD}"
fi
export LIBGL_ALWAYS_SOFTWARE=1
export SDL_AUDIODRIVER=dummy

smoke_one() {
    local driver="$1"
    shift
    echo "  [${driver}] $*"
    if [ "${driver}" = "x11" ]; then
        env -u WAYLAND_DISPLAY SDL_VIDEODRIVER=x11 \
            xvfb-run -a -s "-screen 0 1280x720x24" "$@"
    else
        env -u DISPLAY SDL_VIDEODRIVER=wayland WAYLAND_DISPLAY="${WAYLAND_DISPLAY}" \
            "$@"
    fi
}

run_gui_matrix() {
    local driver="$1"
    smoke_one "${driver}" ./bazel-bin/komodo/komodo paint --frames 3
    smoke_one "${driver}" ./bazel-bin/komodo/komodo run komodo/cartridges/scene3d/main.scm --frames 3
    smoke_one "${driver}" ./bazel-bin/bred/bred --frames 3
    smoke_one "${driver}" ./bazel-bin/simplogic/simplogic --frames 3
    smoke_one "${driver}" ./bazel-bin/spitball/sandbox --frames 3
    smoke_one "${driver}" ./bazel-bin/sfx/sfx --frames 3
    smoke_one "${driver}" ./bazel-bin/daw/daw --frames 3
    smoke_one "${driver}" ./bazel-bin/pixelart/pixelart --frames 3
    smoke_one "${driver}" ./bazel-bin/texture/texture --frames 3
    smoke_one "${driver}" ./bazel-bin/modeler/modeler --frames 3
    smoke_one "${driver}" ./bazel-bin/terminal/terminal --frames 3
    smoke_one "${driver}" ./bazel-bin/terminal/terminal --cartridge --frames 3
    smoke_one "${driver}" ./bazel-bin/studio/studio --frames 3
    smoke_one "${driver}" ./bazel-bin/studio/studio --layout quad --frames 3
}

echo "=== [Linux Verify] Step 3: Windowed X11 (Xvfb + Mesa lavapipe) Smoke Tests ==="
run_gui_matrix x11

echo "=== [Linux Verify] Step 4: Windowed Wayland (Weston headless compositor + Mesa lavapipe) Smoke Tests ==="
mkdir -p /tmp/xdg-runtime
chmod 700 /tmp/xdg-runtime
export XDG_RUNTIME_DIR=/tmp/xdg-runtime
export WAYLAND_DISPLAY=wayland-1
rm -f "${XDG_RUNTIME_DIR}/${WAYLAND_DISPLAY}" "${XDG_RUNTIME_DIR}/${WAYLAND_DISPLAY}.lock"

weston --backend=headless-backend.so --socket="${WAYLAND_DISPLAY}" --width=1280 --height=720 --idle-time=0 \
    >/tmp/weston.log 2>&1 &
WESTON_PID=$!
trap 'kill "${WESTON_PID}" 2>/dev/null || true; wait "${WESTON_PID}" 2>/dev/null || true' EXIT

for _ in $(seq 1 100); do
    if [ -S "${XDG_RUNTIME_DIR}/${WAYLAND_DISPLAY}" ]; then
        break
    fi
    sleep 0.05
done

if [ ! -S "${XDG_RUNTIME_DIR}/${WAYLAND_DISPLAY}" ]; then
    echo "ERROR: Weston headless Wayland compositor failed to start:" >&2
    cat /tmp/weston.log >&2 || true
    exit 1
fi

run_gui_matrix wayland

echo "=== [Linux Verify] ALL LINUX ASAN/RELEASE + X11 + WAYLAND CHECKS PASSED ==="
