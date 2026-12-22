#!/usr/bin/env bash
set -euo pipefail

REPO_ROOT="$(cd "$(dirname "${BASH_SOURCE[0]}")/.." && pwd -P)"

usage() {
    cat <<USAGE
Usage: scripts/brew_stamp.sh URL SHA256 [FORMULA_DIR]

Point every Homebrew formula in FORMULA_DIR (default: Formula/) at a stable source tarball by writing
(or replacing) its url and sha256 lines. The release workflow runs it on a tag;
CI runs it with a file:// tarball of the checkout.

Example:
  git archive --prefix=summa-0.1.0/ -o /tmp/summa-0.1.0.tar.gz HEAD
  scripts/brew_stamp.sh file:///tmp/summa-0.1.0.tar.gz "\$(shasum -a 256 /tmp/summa-0.1.0.tar.gz | cut -d' ' -f1)"
USAGE
}

case "${1:-}" in
    -h|--help)
        usage
        exit 0
        ;;
esac
if [ $# -lt 2 ] || [ $# -gt 3 ]; then
    usage >&2
    exit 1
fi

URL="$1"
SHA256="$2"
FORMULA_DIR="${3:-${REPO_ROOT}/Formula}"
if ! [[ "${SHA256}" =~ ^[0-9a-f]{64}$ ]]; then
    echo "Error: '${SHA256}' is not a sha256 hex digest; compute one with: shasum -a 256 <tarball>" >&2
    exit 1
fi

shopt -s nullglob
formulas=("${FORMULA_DIR}"/*.rb)
if [ ${#formulas[@]} -eq 0 ]; then
    echo "Error: no formulas found in ${FORMULA_DIR}" >&2
    exit 1
fi

for f in "${formulas[@]}"; do
    URL="${URL}" SHA256="${SHA256}" perl -0pi -e '
        s/^  url .*\n  sha256 .*\n//m;
        s/^(  homepage .*\n)/$1  url "$ENV{URL}"\n  sha256 "$ENV{SHA256}"\n/m
            or die "no homepage line in $ARGV\n";
    ' "${f}"
    echo "stamped ${f}"
done
