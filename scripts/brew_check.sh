#!/usr/bin/env bash
set -euo pipefail

REPO_ROOT="$(cd "$(dirname "${BASH_SOURCE[0]}")/.." && pwd -P)"
TAP="${BREW_CHECK_TAP:-summa-local/check}"

usage() {
    cat <<USAGE
Usage: scripts/brew_check.sh [app ...]

Build each Homebrew formula in Formula/ from this checkout, then run
'brew test' and 'brew audit --strict' on it. Defaults to every formula.

The checkout (HEAD plus uncommitted changes to tracked files; untracked files
are left out) is packed into a tarball, and the formulas are copied into the
scratch tap ${TAP} with their url pointing at it, so nothing is fetched from
GitHub. Set BREW_CHECK_TAP to use another tap name.

Remove what it installed with:
  brew uninstall <app ...> && brew untap ${TAP}
USAGE
}

case "${1:-}" in
    -h|--help)
        usage
        exit 0
        ;;
esac

if ! command -v brew >/dev/null 2>&1; then
    echo "Error: brew not found; install Homebrew from https://brew.sh first" >&2
    exit 1
fi

apps=("$@")
if [ ${#apps[@]} -eq 0 ]; then
    for f in "${REPO_ROOT}"/Formula/*.rb; do
        apps+=("$(basename "${f}" .rb)")
    done
fi
for app in "${apps[@]}"; do
    if [ ! -f "${REPO_ROOT}/Formula/${app}.rb" ]; then
        echo "Error: no formula Formula/${app}.rb; available: $(cd "${REPO_ROOT}/Formula" && ls -- *.rb | sed 's/\.rb$//' | tr '\n' ' ')" >&2
        exit 1
    fi
done

version="$(sed -n 's/^ *version = "\(.*\)",$/\1/p' "${REPO_ROOT}/MODULE.bazel" | head -n 1)"
work="$(mktemp -d)"
trap 'rm -rf "${work}"' EXIT
tarball="${work}/summa-${version}.tar.gz"
tree="$(cd "${REPO_ROOT}" && git stash create)"
(cd "${REPO_ROOT}" && git archive --prefix="summa-${version}/" -o "${tarball}" "${tree:-HEAD}")
sha256="$(shasum -a 256 "${tarball}" | cut -d' ' -f1)"

if ! brew tap | grep -qx "${TAP}"; then
    brew tap-new --no-git "${TAP}" >/dev/null
fi
tap_dir="$(brew --repo "${TAP}")/Formula"
mkdir -p "${tap_dir}"
for app in "${apps[@]}"; do
    cp -f "${REPO_ROOT}/Formula/${app}.rb" "${tap_dir}/"
done
"${REPO_ROOT}/scripts/brew_stamp.sh" "file://${tarball}" "${sha256}" "${tap_dir}" >/dev/null

export HOMEBREW_NO_AUTO_UPDATE=1
for app in "${apps[@]}"; do
    echo "=== ${app}"
    brew install --build-from-source "${TAP}/${app}"
    brew test "${TAP}/${app}"
done
brew audit --strict "${apps[@]/#/${TAP}/}"
echo "All formulas built, tested and audited: ${apps[*]}"
