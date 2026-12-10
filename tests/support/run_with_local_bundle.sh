#!/bin/sh
# Runs a command against a copy of the macOS application bundle $1 on the
# startup volume (tests/support/local_bundle.sh says why): every argument
# after the bundle that names it is replaced by the copy. The command's exit
# status is the script's (77, a skip, included); the copy is removed after.
#
# Usage: run_with_local_bundle.sh <bundle.app> <command> [argument...]
set -eu
bundle=${1%/}
shift
copy=$(sh "$(dirname "$0")/local_bundle.sh" "$bundle")
trap 'rm -rf "$(dirname "$copy")"' EXIT
command=$1
shift
for argument in "$@"; do
    shift
    if [ "${argument%/}" = "$bundle" ]; then set -- "$@" "$copy"; else set -- "$@" "$argument"; fi
done
status=0
"$command" "$@" || status=$?
exit "$status"
