#!/bin/sh
# Copies the macOS application bundle $1 into a new directory on the startup
# volume (tests/support/startup_scratch.sh, which also says why) and prints the copy's path; the caller removes the copy's parent
# directory when the run ends.
#
# macOS asks for a privacy approval, per application, before a program runs
# from or opens files on a removable volume (a build tree on an external
# disk), and every build makes the test bundles new applications. A test
# waiting on that prompt times out. The copy runs from the startup volume,
# and each library its executable loads through @rpath from outside the
# bundle (the sanitizer runtime) is copied beside the executable, which
# @executable_path, its first rpath, finds first. `ditto` keeps the bundle's
# signature and attributes.
set -eu
bundle=${1%/}
directory=$(sh "$(dirname "$0")/startup_scratch.sh" bundle)
copy="$directory/$(basename "$bundle")"
/usr/bin/ditto "$bundle" "$copy"
name=$(/usr/bin/plutil -extract CFBundleExecutable raw "$copy/Contents/Info.plist" 2>/dev/null ||
    basename "$bundle" .app)
executable="$copy/Contents/MacOS/$name"
rpaths=$(/usr/bin/otool -l "$executable" | /usr/bin/awk '/cmd LC_RPATH/ { getline; getline; print $2 }')
for library in $(/usr/bin/otool -L "$executable" | /usr/bin/awk '$1 ~ /^@rpath\// { sub("@rpath/", "", $1); print $1 }'); do
    [ -f "$copy/Contents/MacOS/$library" ] && continue
    for path in $rpaths; do
        case "$path" in @*) continue ;; esac
        if [ -f "$path/$library" ]; then
            cp "$path/$library" "$copy/Contents/MacOS/"
            break
        fi
    done
done
printf '%s\n' "$copy"
