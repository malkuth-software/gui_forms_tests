#!/bin/sh
# Prints a new directory on the macOS startup volume, named for $1
# (gui_forms_<name>.XXXXXX), for the files a test application reads or
# writes while it runs: its staged bundle, its inputs and its output.
#
# macOS asks a privacy approval, per application, before a program opens
# files on a removable volume (a build tree on an external disk), and every
# build signs the test applications anew (ad hoc: their designated
# requirement is the build's cdhash), so a grant never outlives a rebuild
# and an unattended run waits on the prompt until it times out. The
# directory is the user's own temporary directory (DARWIN_USER_TEMP_DIR),
# which is always on the startup volume, whatever TMPDIR names: a TMPDIR on
# the build's volume would put the application back on it. Where that
# directory is not on the startup volume, the script fails at once (status
# 3) rather than let the test wait on a prompt.
set -eu
name=${1:-run}
base=$(/usr/bin/getconf DARWIN_USER_TEMP_DIR 2>/dev/null || true)
[ -n "$base" ] || base=/private/tmp/
mount=$(/bin/df -P "$base" | /usr/bin/awk 'NR == 2 { print $6 }')
case "$mount" in
    / | /System/Volumes/Data) ;;
    *)
        echo "startup_scratch: $base is on $mount, not the startup volume; a test application there waits on a privacy prompt" >&2
        exit 3
        ;;
esac
/usr/bin/mktemp -d "${base%/}/gui_forms_${name}.XXXXXX"
