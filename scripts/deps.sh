#!/bin/sh
# Fetch the toolchain and reference repositories: git submodules under third_party/,
# each pinned to the commit this repository was built and tested with (see .gitmodules).
#
#   scripts/deps.sh              what building and uploading need: oscar64, f256lib-oscar64, FoenixMgr
#   scripts/deps.sh all          those and the reference repositories (documentation, emulator, ...)
#   scripts/deps.sh oscar64 ...  only the ones named
#
# To move one to a newer commit: git -C third_party/<name> pull, then commit the change here.
set -eu
cd "$(dirname "$0")/.."
case "${1:-}" in
	"")  set -- oscar64 f256lib-oscar64 FoenixMgr ;;
	all) set -- ;;
esac
for name in "$@"; do set -- "$@" "third_party/$name"; shift; done
git submodule update --init --depth 1 "$@"
