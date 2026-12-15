"""Checks a frame's documents when the frame itself crashes (frame programs, F6 (a)).

Runs gui_forms_frame_lifecycle_tests in its `frame_crash` mode: a frame with
one document (gui_forms_frame_document_probe) that has an unsaved change;
once the document's recovery copy is on disk the frame aborts. Then:

- the document's program must end within the bound (the channel's end on
  POSIX, the job object on Windows): no orphan;
- the recovery copy must remain, holding the change;
- `frame_reopen`, the next launch, must offer the copy and the program must
  take the change in.

This catches the orphan class and the lost-work class for the one event the
in-process matrix cannot make: the frame's own death.

    python3 -B tools/frame_crash_check.py <gui_forms_frame_lifecycle_tests>

Prints one line per step and exits 0 when every step passed.
"""

import os
import shutil
import subprocess
import sys
import tempfile
import time


def alive(pid):
    if os.name == "nt":
        import ctypes

        synchronize = 0x00100000
        handle = ctypes.windll.kernel32.OpenProcess(synchronize, False, pid)
        if not handle:
            return False
        try:
            return ctypes.windll.kernel32.WaitForSingleObject(handle, 0) == 0x102
        finally:
            ctypes.windll.kernel32.CloseHandle(handle)
    try:
        os.kill(pid, 0)
    except ProcessLookupError:
        return False
    except PermissionError:
        return True
    return True


def fail(message):
    print("FAIL " + message)
    sys.exit(1)


def main():
    if len(sys.argv) != 2:
        print(__doc__)
        return 2
    program = sys.argv[1]
    folder = tempfile.mkdtemp(prefix="gui_forms_frame_crash-")
    try:
        crashed = subprocess.run([program, "frame_crash", folder], timeout=60, check=False)
        if crashed.returncode in (0, 1, 13, 14):
            fail("the frame did not crash as planned (exit %d)" % crashed.returncode)
        print("ok the frame crashed (exit %d)" % crashed.returncode)
        pids = [name for name in os.listdir(folder) if name.endswith(".pid")]
        if len(pids) != 1:
            fail("the document wrote no process ID")
        with open(os.path.join(folder, pids[0]), encoding="ascii") as handle:
            pid = int(handle.read().strip())
        deadline = time.monotonic() + 15.0
        while alive(pid) and time.monotonic() < deadline:
            time.sleep(0.05)
        if alive(pid):
            fail("the document's program outlived its frame")
        print("ok the document's program ended with its frame")
        copy = os.path.join(folder, "doc1.recovery")
        if not os.path.exists(copy):
            fail("no recovery copy remains")
        with open(copy, "rb") as handle:
            if handle.read() != b"unsaved at the crash":
                fail("the recovery copy does not hold the change")
        print("ok the recovery copy holds the change")
        reopened = subprocess.run([program, "frame_reopen", folder], timeout=60, check=False)
        if reopened.returncode != 0:
            fail("the next launch did not recover the change (exit %d)" % reopened.returncode)
        print("ok the next launch offered the copy and the change came back")
    finally:
        shutil.rmtree(folder, ignore_errors=True)
    return 0


if __name__ == "__main__":
    sys.exit(main())
