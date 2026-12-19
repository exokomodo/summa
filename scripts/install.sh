#!/usr/bin/env bash
set -euo pipefail

REPO_ROOT="$(cd "$(dirname "${BASH_SOURCE[0]}")/.." && pwd -P)"
ALL_APPS=(bred daw daybreak komodo modeler pixelart sfx simplogic spitball studio terminal texture)

MODE="release"
PREFIX="${PREFIX:-${HOME}/.local/bin}"
DEBUG_CONFIG="${DEBUG_CONFIG:-asan}"
REBUILD=0
NO_BUILD=0
FORCE=0
SELECTED_APPS=()

usage() {
    cat <<EOF
Usage: scripts/install.sh [options] [app ...]

Build (if missing) and symlink summa application binaries from this repo's
Bazel output directories into PREFIX (default: ~/.local/bin).

Options:
  --mode MODE          release (default), debug, all, or uninstall
  --prefix DIR         Install directory (default: \${PREFIX:-~/.local/bin})
  --debug-config CFG   Bazel config for debug builds: 'dbg' (-c dbg) or a
                       --config=<CFG> name (default: \${DEBUG_CONFIG:-asan})
  --apps LIST          Space- or comma-separated subset of apps to install
  --rebuild            Run bazel build even if target binaries already exist
  --no-build           Fail instead of invoking bazel build for missing binaries
  --force              Overwrite non-symlink files, or uninstall foreign symlinks
  -h, --help           Show this help and exit

Apps:
  ${ALL_APPS[*]}
EOF
}

app_is_valid() {
    case "$1" in
        bred|daw|daybreak|komodo|modeler|pixelart|sfx|simplogic|spitball|studio|terminal|texture) return 0 ;;
        *) return 1 ;;
    esac
}

app_bazel_target() {
    case "$1" in
        spitball) printf '%s\n' "//spitball:sandbox" ;;
        *) printf '//%s:%s\n' "$1" "$1" ;;
    esac
}

app_rel_bin() {
    case "$1" in
        spitball) printf '%s\n' "spitball/sandbox" ;;
        *) printf '%s/%s\n' "$1" "$1" ;;
    esac
}

app_needs_runfiles() {
    case "$1" in
        bred|simplogic|spitball|studio|terminal) return 0 ;;
        *) return 1 ;;
    esac
}

add_app() {
    local name="$1"
    if [ -z "${name}" ]; then
        return 0
    fi
    if ! app_is_valid "${name}"; then
        echo "Error: unknown app '${name}'. Valid apps: ${ALL_APPS[*]}" >&2
        exit 1
    fi
    local existing
    if [ ${#SELECTED_APPS[@]} -gt 0 ]; then
        for existing in "${SELECTED_APPS[@]}"; do
            if [ "${existing}" = "${name}" ]; then
                return 0
            fi
        done
    fi
    SELECTED_APPS+=("${name}")
}

add_app_list() {
    local raw="$1"
    local normalized="${raw//,/ }"
    local item
    for item in ${normalized}; do
        add_app "${item}"
    done
}

while [ $# -gt 0 ]; do
    case "$1" in
        --mode)
            if [ $# -lt 2 ]; then
                echo "Error: --mode requires an argument" >&2
                exit 1
            fi
            MODE="$2"
            shift 2
            ;;
        --prefix)
            if [ $# -lt 2 ]; then
                echo "Error: --prefix requires an argument" >&2
                exit 1
            fi
            PREFIX="$2"
            shift 2
            ;;
        --debug-config)
            if [ $# -lt 2 ]; then
                echo "Error: --debug-config requires an argument" >&2
                exit 1
            fi
            DEBUG_CONFIG="$2"
            shift 2
            ;;
        --apps)
            if [ $# -lt 2 ]; then
                echo "Error: --apps requires an argument" >&2
                exit 1
            fi
            add_app_list "$2"
            shift 2
            ;;
        --rebuild)
            REBUILD=1
            shift
            ;;
        --no-build)
            NO_BUILD=1
            shift
            ;;
        --force)
            FORCE=1
            shift
            ;;
        -h|--help)
            usage
            exit 0
            ;;
        --)
            shift
            while [ $# -gt 0 ]; do
                add_app "$1"
                shift
            done
            ;;
        -*)
            echo "Error: unknown option '$1'" >&2
            usage >&2
            exit 1
            ;;
        *)
            add_app "$1"
            shift
            ;;
    esac
done

case "${MODE}" in
    release|debug|all|uninstall) ;;
    *)
        echo "Error: invalid --mode '${MODE}' (expected release, debug, all, or uninstall)" >&2
        exit 1
        ;;
esac

if [ "${REBUILD}" -eq 1 ] && [ "${NO_BUILD}" -eq 1 ]; then
    echo "Error: --rebuild and --no-build cannot be used together" >&2
    exit 1
fi

if [ ${#SELECTED_APPS[@]} -eq 0 ]; then
    SELECTED_APPS=("${ALL_APPS[@]}")
fi

guess_out_bin_rel() {
    local mode="$1"
    local os arch cpu mode_dir
    os="$(uname -s)"
    arch="$(uname -m)"
    case "${os}/${arch}" in
        Darwin/arm64) cpu="darwin_arm64" ;;
        Darwin/x86_64) cpu="darwin_x86_64" ;;
        Linux/x86_64) cpu="k8" ;;
        Linux/aarch64) cpu="aarch64" ;;
        *) return 1 ;;
    esac
    case "${mode}" in
        release) mode_dir="opt" ;;
        debug) mode_dir="dbg" ;;
        *) return 1 ;;
    esac
    printf 'bazel-out/%s-%s/bin\n' "${cpu}" "${mode_dir}"
}

set_bazel_flags() {
    local mode="$1"
    BAZEL_FLAGS=()
    if [ "${mode}" = "release" ]; then
        BAZEL_FLAGS=(--config=release)
    elif [ "${DEBUG_CONFIG}" = "dbg" ]; then
        BAZEL_FLAGS=(-c dbg)
    else
        BAZEL_FLAGS=("--config=${DEBUG_CONFIG}")
    fi
}

resolve_out_bin_rel() {
    local first_target="$1"
    local first_rel="$2"
    local line matched=""
    while IFS= read -r line; do
        case "${line}" in
            *"/${first_rel}")
                matched="${line%/${first_rel}}"
                break
                ;;
        esac
    done < <(cd "${REPO_ROOT}" && bazel cquery "${BAZEL_FLAGS[@]}" --output=files "${first_target}" 2>/dev/null)
    if [ -z "${matched}" ]; then
        echo "Error: failed to resolve Bazel output directory for ${first_target}" >&2
        exit 1
    fi
    printf '%s\n' "${matched}"
}

binary_ready() {
    local abs_bin="$1"
    local app="$2"
    if [ ! -x "${abs_bin}" ]; then
        return 1
    fi
    if app_needs_runfiles "${app}" && [ ! -d "${abs_bin}.runfiles" ]; then
        return 1
    fi
    return 0
}

install_mode() {
    local mode="$1"
    local suffix=""
    local label="release"
    if [ "${mode}" = "debug" ]; then
        suffix="-debug"
        label="debug (${DEBUG_CONFIG})"
    fi

    set_bazel_flags "${mode}"

    local guess=""
    local out_bin_rel=""
    local all_ready=0
    if guess="$(guess_out_bin_rel "${mode}")"; then
        if [ -d "${REPO_ROOT}/${guess}" ]; then
            all_ready=1
            local app rel
            for app in "${SELECTED_APPS[@]}"; do
                rel="$(app_rel_bin "${app}")"
                if ! binary_ready "${REPO_ROOT}/${guess}/${rel}" "${app}"; then
                    all_ready=0
                    break
                fi
            done
        fi
    fi

    if [ "${REBUILD}" -eq 0 ] && [ "${all_ready}" -eq 1 ]; then
        out_bin_rel="${guess}"
    else
        local first_app="${SELECTED_APPS[0]}"
        local first_target first_rel
        first_target="$(app_bazel_target "${first_app}")"
        first_rel="$(app_rel_bin "${first_app}")"
        if [ "${NO_BUILD}" -eq 1 ] && [ -n "${guess}" ] && [ -d "${REPO_ROOT}/${guess}" ]; then
            out_bin_rel="${guess}"
        else
            out_bin_rel="$(resolve_out_bin_rel "${first_target}" "${first_rel}")"
        fi

        local to_build=()
        local missing_desc=()
        local app target rel
        for app in "${SELECTED_APPS[@]}"; do
            target="$(app_bazel_target "${app}")"
            rel="$(app_rel_bin "${app}")"
            if [ "${REBUILD}" -eq 1 ]; then
                to_build+=("${target}")
            elif ! binary_ready "${REPO_ROOT}/${out_bin_rel}/${rel}" "${app}"; then
                to_build+=("${target}")
                missing_desc+=("${app} (${REPO_ROOT}/${out_bin_rel}/${rel})")
            fi
        done

        if [ ${#to_build[@]} -gt 0 ]; then
            if [ "${NO_BUILD}" -eq 1 ]; then
                echo "Error: missing ${label} binaries (re-run without --no-build):" >&2
                local m
                for m in "${missing_desc[@]}"; do
                    echo "  - ${m}" >&2
                done
                exit 1
            fi
            echo "Building ${#to_build[@]} ${label} target(s): ${to_build[*]}"
            (cd "${REPO_ROOT}" && bazel build "${BAZEL_FLAGS[@]}" "${to_build[@]}")
        fi
    fi

    local app rel src dst
    for app in "${SELECTED_APPS[@]}"; do
        rel="$(app_rel_bin "${app}")"
        src="${REPO_ROOT}/${out_bin_rel}/${rel}"
        if ! binary_ready "${src}" "${app}"; then
            echo "Error: expected ${label} binary not ready at ${src}" >&2
            exit 1
        fi
    done

    mkdir -p "${PREFIX}"
    echo "Installing ${label} symlinks into ${PREFIX}:"
    for app in "${SELECTED_APPS[@]}"; do
        rel="$(app_rel_bin "${app}")"
        src="${REPO_ROOT}/${out_bin_rel}/${rel}"
        dst="${PREFIX}/${app}${suffix}"
        if [ -e "${dst}" ] && [ ! -L "${dst}" ]; then
            if [ "${FORCE}" -eq 1 ]; then
                rm -f "${dst}"
            else
                echo "Error: ${dst} exists and is not a symlink (pass --force to replace)" >&2
                exit 1
            fi
        fi
        ln -sfn "${src}" "${dst}"
        echo "  ${app}${suffix} -> ${src}"
    done
}

uninstall_apps() {
    local app suffix dst target
    for app in "${SELECTED_APPS[@]}"; do
        for suffix in "" "-debug"; do
            dst="${PREFIX}/${app}${suffix}"
            if [ ! -L "${dst}" ]; then
                continue
            fi
            target="$(readlink "${dst}")"
            case "${target}" in
                "${REPO_ROOT}/bazel-out/"*|"${REPO_ROOT}/bazel-bin/"*)
                    rm -f "${dst}"
                    echo "  removed ${dst}"
                    ;;
                *)
                    if [ "${FORCE}" -eq 1 ]; then
                        rm -f "${dst}"
                        echo "  removed ${dst} (--force)"
                    else
                        echo "  skipped ${dst} (points to ${target}, not this repo; pass --force to remove)"
                    fi
                    ;;
            esac
        done
    done
}

print_path_hint_if_needed() {
    local resolved_prefix=""
    if [ -d "${PREFIX}" ]; then
        resolved_prefix="$(cd "${PREFIX}" && pwd -P)"
    fi
    case ":${PATH}:" in
        *":${PREFIX}:"*) return 0 ;;
    esac
    if [ -n "${resolved_prefix}" ]; then
        case ":${PATH}:" in
            *":${resolved_prefix}:"*) return 0 ;;
        esac
    fi
    echo "Note: ${PREFIX} is not on PATH. Add it with:"
    echo "  export PATH=\"${PREFIX}:\$PATH\""
}

case "${MODE}" in
    release)
        install_mode release
        print_path_hint_if_needed
        ;;
    debug)
        install_mode debug
        print_path_hint_if_needed
        ;;
    all)
        install_mode release
        install_mode debug
        print_path_hint_if_needed
        ;;
    uninstall)
        uninstall_apps
        ;;
esac
