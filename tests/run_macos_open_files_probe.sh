#!/bin/sh
# Drives gui_forms_macos_open_files_probe_app with LaunchServices (Mac handoff
# 2026-11-09, item 2d). `open -a` sends the open-documents Apple Event: first
# at launch (a.txt), then to the running application (b.txt and c.txt, then
# quit.txt, which closes it). The application logs what reached
# Application (tests/macos_open_files_probe_app.mm); this script checks the
# log: a.txt queued until the late subscriber took it, b.txt and c.txt in one
# open_files_requested event, in order, then quit.txt.
#
# Usage: run_macos_open_files_probe.sh BUNDLE OUTPUT_DIRECTORY
# The log is kept at handoff_open_files/log.txt beside the bundle.
set -eu
bundle=$1
# OUTPUT_DIRECTORY is no longer written: everything goes through the
# temporary directory.
output=$2
# The inputs and the application's log live in the temporary directory, and
# the log is copied beside the build at the end: macOS refuses a launched
# application's reads and writes on a removable volume (a build tree on an
# external disk) without a per-app privacy approval. The application takes
# its log path from GUI_FORMS_OPEN_FILES_LOG (open --env, at launch).
scratch=$(sh "$(dirname "$0")/support/startup_scratch.sh" open_files)
# Real paths, as AppKit reports the opened files (/private/var, not /var).
scratch=$(cd "$scratch" && pwd -P)
inputs="$scratch/inputs"
mkdir -p "$inputs"
for name in a.txt b.txt c.txt quit.txt; do printf 'probe\n' > "$inputs/$name"; done
log="$scratch/log.txt"
kept="$(dirname "$bundle")/handoff_open_files/log.txt"
mkdir -p "$(dirname "$kept")"
rm -f "$kept"
# A copy on the startup volume runs (tests/support/local_bundle.sh); the log
# is still kept beside the built bundle.
bundle=$(sh "$(dirname "$0")/support/local_bundle.sh" "$bundle")
keep_log() {
    if [ -f "$log" ]; then cp "$log" "$kept" || true; fi
    rm -rf "$scratch" "$(dirname "$bundle")"
}
trap keep_log EXIT
executable="$bundle/Contents/MacOS/"
pkill -f "$executable" 2>/dev/null || true
# A bundle rebuilt in place is registered with LaunchServices again on its
# first launch; register it first, so the launch's open-documents event is
# not spent on that (cp32 gate: a.txt reached neither the queue nor an
# event, while the later requests did).
lsregister=/System/Library/Frameworks/CoreServices.framework/Frameworks/LaunchServices.framework/Support/lsregister
if [ -x "$lsregister" ]; then "$lsregister" -f "$bundle" || true; fi

if ! open --env "GUI_FORMS_OPEN_FILES_LOG=$log" -a "$bundle" "$inputs/a.txt"; then
    echo "FAIL open -a refused the launch request"
fi
sleep 4
open -a "$bundle" "$inputs/b.txt" "$inputs/c.txt"
sleep 2
open -a "$bundle" "$inputs/quit.txt"
waited=0
while pgrep -f "$executable" >/dev/null 2>&1; do
    waited=$((waited + 1))
    if [ "$waited" -gt 40 ]; then
        echo "FAIL the probe application did not exit"
        pkill -f "$executable" || true
        break
    fi
    sleep 0.5
done

failures=0
if [ ! -f "$log" ]; then
    echo "FAIL no log at $log"
    echo "failures=1"
    exit 1
fi
echo "--- log"
cat "$log"
echo "---"
expect() {
    if grep -Fqx -- "$2" "$log"; then
        echo "PASS $1: $2"
    else
        echo "FAIL $1: expected the line '$2'"
        failures=$((failures + 1))
    fi
}
expect "launch request queued for the late subscriber" "queued: $inputs/a.txt"
expect "request during the run raised open_files_requested, in order" "event: $inputs/b.txt $inputs/c.txt"
expect "quit request during the run" "event: $inputs/quit.txt"
expect "the window closed" "close: accepted"
expect "the run ended" "run: accepted"
echo "failures=$failures"
[ "$failures" -eq 0 ]
