#!/usr/bin/env python3
"""Build and run GUI.Forms' tests against the pinned test cache: CI's entry
point, and the one to run locally (same steps, same inputs).

Steps:
  1. fetch the test cache gui_forms.lock names (tools/fetch_test_cache.py),
     or take --archive, and put template_harness at the commit its
     source/harness.lock names beside the cache's source/
     (<cache>/template_harness), as tests.yml does: GUI.Forms'
     cmake/llvm.cmake runs that harness's pinned_lld.py for the macOS
     linker, and its checkers live there;
  2. configure the tests with the cache's settings (cmake -C
     <cache>/settings.cmake: its toolchain file, build type and flags) and
     GUI_FORMS_TEST_CACHE, with ccache as the compiler launcher when present;
  3. build every test program, or only those --changed selects;
  4. run ctest over the same selection, every test limited to
     TEST_TIMEOUT_SECONDS (ctest --timeout; the CMake sets each test's own).

Steps 2 to 4 run under the step watchdog (tools/step_watchdog.py; owner,
2026-11-29: "30 minutes is the budget. if it goes over 50 minutes this is a
problem."): the configure and the build share --build-budget (20 min), the
tests have --test-budget (10 min), and each step trips when it makes no
progress for --stall (5 min: no ninja "[n/N]" line, no ctest completion line,
no configure output). --deadline (an epoch time, default
$STEP_WATCHDOG_DEADLINE, which the workflows set from the job's start) cuts
any budget that would end later, so a trip comes before GitHub's
timeout-minutes. A trip prints the tests that started without finishing,
kills the step's whole process tree and ends the run with status 124 and
"watchdog: <step> stalled" or "watchdog: <step> over budget (<n> min)".

Selection (--changed BASE): the files that differ from BASE (git diff
BASE...HEAD, plus the working tree). When every one is a source of a test
program (CMake's file API names the targets that compile it), only those
programs are built and only the tests that run them are run. Anything else
changed (a header, a fixture, the CMake, gui_forms.lock, a tool) selects the
whole suite, as does --all (checkpoints) or no --changed.

Compile shards (--compile-shard K/N): a cold build of the suite is more
compile work than one 4-core job does within its budget (Windows: 1411 of
2005 steps in 20 minutes, gui_forms_tests#12, job 143985889432). N jobs
each configure the same tree (the same cache, options and paths), compile
a share of its objects through ccache and stop there; the tests job takes
the union of their compiler caches (tests.yml's compile-shards job) and hits
for those objects, so it links and runs. ccache entries are content-addressed
files, so the union is a valid cache; a shard that failed or never ran costs
the tests job hits, never a wrong object. The objects are read from ninja
(`ninja -t commands all`: each command's `-o` output with an object suffix),
weighed by their sources' sizes and dealt heaviest first to the lightest
shard, and handed to ninja in batches whose command
line stays within COMMAND_LINE_LIMIT (Windows takes 32767 characters).

Cross builds (--cross-pack FILE, --run-pack FILE): the Linux build host
cross-compiles linux-arm64 for the arm64 test host, which never compiles
(owner, 2026-12-14). On the build host, --platform linux-arm64 --cross-pack
configures against the linux-arm64 test cache (its toolchain file is gui_forms'
cmake/llvm-linux-target.cmake; GUI_FORMS_LINUX_TARGET names the target),
builds what the selection chose and the --also-build targets, and packs the
build tree, the cache and the selected test names (tools/run_pack.py) instead
of running ctest. On the test host, --run-pack unpacks a pack of this host's
platform, revision and checkout path and runs ctest over the selection it
names, under the same watchdog and limits.

The build tree is .build/<platform>[-sanitize] (--build-dir to change it).
A failed step stops the run with that step's status (a failed build after
compiling and linking everything it could, ninja -k 0); the build and test
logs stay in the build tree.
"""
from __future__ import annotations

import argparse
import hashlib
import json
import os
from pathlib import Path
import re
import shlex
import shutil
import subprocess
import sys
import time

import fetch_test_cache
import run_pack
import step_watchdog

ROOT: Path = Path(__file__).resolve().parents[1]
SOURCE_SUFFIXES: frozenset[str] = frozenset({'.c', '.cc', '.cpp', '.cxx', '.m', '.mm'})
# ctest --timeout: the limit of a test the CMake gave none (it gives every test
# one: 60 s in the normal suite, scaled in the sanitizer trees; CMakeLists.txt).
TEST_TIMEOUT_SECONDS: int = 60
# The step watchdog's defaults, in minutes: build + tests stay under the
# owner's 30-minute budget.
BUILD_BUDGET_MINUTES: float = 20.0
TEST_BUDGET_MINUTES: float = 10.0
STALL_MINUTES: float = 5.0
DEADLINE_VARIABLE: str = 'STEP_WATCHDOG_DEADLINE'
# A compile shard's objects: the outputs ninja's compile commands name.
OBJECT_SUFFIXES: tuple[str, ...] = ('.o', '.obj')
# The longest ninja command line a compile shard runs, well within Windows'
# 32767 characters (the shell passes the line through).
COMMAND_LINE_LIMIT: int = 24000
HARNESS_DIRECTORY: str = 'template_harness'


def harness_pin(source: Path) -> tuple[str, str]:
    """The repository and commit [harness] of `source`/harness.lock names."""
    lock: Path = source / 'harness.lock'
    text: str = lock.read_text(encoding='utf-8')
    repository: re.Match[str] | None = re.search(r'^repository\s*=\s*"([A-Za-z0-9_.-]+/[A-Za-z0-9_.-]+)"', text,
                                                 re.MULTILINE)
    commit: re.Match[str] | None = re.search(r'^commit\s*=\s*"([0-9a-f]{40})"', text, re.MULTILINE)
    if repository is None or commit is None:
        raise ValueError(f'{lock} names no [harness] repository and 40-digit commit')
    return repository.group(1), commit.group(1)


def git_head(checkout: Path) -> str | None:
    """The commit `checkout` has checked out, or None when it is no git checkout."""
    if not (checkout / '.git').exists():
        return None
    completed: subprocess.CompletedProcess[str] = subprocess.run(
        ['git', '-C', str(checkout), 'rev-parse', 'HEAD'], capture_output=True, text=True, check=False)
    return completed.stdout.strip() if completed.returncode == 0 else None


def has_commit(checkout: Path, commit: str) -> bool:
    """Whether the git checkout `checkout` holds `commit`."""
    if not (checkout / '.git').exists():
        return False
    completed: subprocess.CompletedProcess[str] = subprocess.run(
        ['git', '-C', str(checkout), 'cat-file', '-e', commit + '^{commit}'], capture_output=True, text=True,
        check=False)
    return completed.returncode == 0


def place_harness(cache: Path, sibling: Path | None = None) -> Path:
    """template_harness at the commit <cache>/source/harness.lock names, in <cache>/template_harness.

    Kept when already there. Fetched from `sibling` (default: the
    template_harness checkout beside this one) when that holds the commit,
    which needs no network; else from the pinned repository on GitHub.
    Raises OSError or ValueError, naming what failed."""
    repository, commit = harness_pin(cache / 'source')
    target: Path = cache / HARNESS_DIRECTORY
    if git_head(target) == commit:
        return target
    nearby: Path = sibling if sibling is not None else ROOT.parent / HARNESS_DIRECTORY
    origin: str = str(nearby) if has_commit(nearby, commit) else f'https://github.com/{repository}'
    if target.exists():
        shutil.rmtree(target)
    target.mkdir(parents=True)
    for command in (['git', 'init', '-q', str(target)],
                    ['git', '-C', str(target), 'fetch', '-q', '--depth', '1', origin, commit],
                    ['git', '-C', str(target), 'checkout', '-q', '--detach', 'FETCH_HEAD']):
        completed: subprocess.CompletedProcess[str] = subprocess.run(command, capture_output=True, text=True,
                                                                     check=False)
        if completed.returncode != 0:
            raise OSError(f'cannot place template_harness {commit} from {origin}: {" ".join(command[1:4])}: '
                          f'{(completed.stderr or completed.stdout).strip()}')
    if git_head(target) != commit:
        raise OSError(f'template_harness in {target} is not at the pinned {commit}')
    return target


def run(command: list[str], **options: object) -> None:
    """Runs a command, echoing it; raises on failure."""
    print('+ ' + ' '.join(command), flush=True)
    subprocess.run(command, check=True, **options)  # type: ignore[arg-type]


def run_supervised(command: list[str], phase: step_watchdog.Phase) -> None:
    """Runs a command under the step watchdog, echoing it; raises
    CalledProcessError on failure or on a trip (status 124)."""
    print('+ ' + ' '.join(command), flush=True)
    outcome: step_watchdog.Outcome = step_watchdog.supervise(command, phase)
    if outcome.status != 0:
        raise subprocess.CalledProcessError(outcome.status, command)


def phase(name: str, started: float, budget_minutes: float, stall_minutes: float, deadline: float | None,
          progress: tuple[re.Pattern[str], ...]) -> step_watchdog.Phase:
    """A watchdog phase whose budget runs from started (a time.monotonic()
    value), cut short by deadline (an epoch time) when that comes first."""
    end: float = started + budget_minutes * 60.0
    if deadline is not None:
        cut: float = time.monotonic() + (deadline - time.time())
        if cut < end:
            end = cut
            budget_minutes = max(0.0, (end - started) / 60.0)
            print(f'ci_tests: the job deadline leaves {name} {budget_minutes:.1f} min', flush=True)
    return step_watchdog.Phase(name=name, deadline=end, stall_seconds=stall_minutes * 60.0,
                               budget_minutes=budget_minutes, progress=progress)


def deadline_argument(text: str | None) -> float | None:
    """--deadline's value (or the environment's): an epoch time, or None."""
    if not text:
        return None
    return float(text)


def changed_files(base: str) -> list[str] | None:
    """The repository-relative paths that differ from base (committed or not),
    or None when git cannot say (the caller then runs the whole suite).

    A failing git command is reported with its own message: it used to end the
    run with git's exit status (128) and nothing printed."""
    listing: set[str] = set()
    command: list[str]
    for command in (['git', 'diff', '--name-only', base + '...HEAD'], ['git', 'diff', '--name-only', 'HEAD'],
                    ['git', 'ls-files', '--others', '--exclude-standard']):
        completed: subprocess.CompletedProcess[str] = subprocess.run(command, cwd=ROOT, check=False,
                                                                     capture_output=True, text=True)
        if completed.returncode != 0:
            print(f'selection: {" ".join(command)} failed ({completed.returncode}) in {ROOT}: '
                  f'{completed.stderr.strip()}', flush=True)
            return None
        listing.update(line for line in completed.stdout.splitlines() if line)
    return sorted(listing)


# The LLVM runtime prefix a test cache's settings name: GUI.Forms' CI records
# its own (/home/runner/work/gui_forms/gui_forms/.build/toolchain/llvm-23.1.7-...),
# which is not where this checkout's runtime is.
RECORDED_RUNTIME: re.Pattern[str] = re.compile(r'[^"\s]*/llvm-\d+\.\d+\.\d+-[A-Za-z0-9_.-]+(?=/(?:include|lib)/)')


# The lld flags gui_forms' cmake/llvm.cmake adds to the link settings: the
# settings of a cache packed before gui_forms recorded the linker by identity
# name gui_forms CI's pinned ld64.lld by its absolute path
# (/Users/runner/work/gui_forms/gui_forms/.toolchain/lld/<sha256>/ld64.lld,
# gui_forms_tests#12), which is not on this runner. Dropped here, the cache's
# toolchain file adds them again for the pinned lld it finds through the
# harness placed beside the cache (pinned_lld.py), and check_linker checks
# that program against the identity the manifest records.
LINKER_SETTING_LINE: re.Pattern[str] = re.compile(
    r'^(set\(CMAKE_(?:EXE|SHARED|MODULE)_LINKER_FLAGS ")((?:[^"\\]|\\.)*)(".*)$', re.MULTILINE)
LLD_FLAG: re.Pattern[str] = re.compile(
    r'(?:^|\s+)(?:-fuse-ld=lld|\\"--ld-path=[^"\\]*\\"|--ld-path=[^\s"\\]+)(?=\s|$)')


def without_lld_flags(text: str) -> tuple[str, int]:
    """The settings text with the lld flags gone from the link settings, and
    how many settings changed."""
    changed: int = 0

    def strip(match: re.Match[str]) -> str:
        nonlocal changed
        value: str = LLD_FLAG.sub('', match.group(2)).strip()
        if value != match.group(2):
            changed += 1
        return match.group(1) + value + match.group(3)

    result: str = LINKER_SETTING_LINE.sub(strip, text)
    return result, changed


def cached_value(build: Path, name: str) -> str | None:
    """A CMakeCache.txt entry's value, or None."""
    try:
        text: str = (build / 'CMakeCache.txt').read_text(encoding='utf-8', errors='replace')
    except OSError:
        return None
    found: re.Match[str] | None = re.search(r'^' + re.escape(name) + r':[A-Z]+=(.*)$', text, re.MULTILINE)
    return found.group(1).strip() if found is not None else None


def check_linker(cache: Path, build: Path) -> str | None:
    """None when the linker this configure chose is the one the cache was
    built with, by identity (the manifest's linker: name and program
    SHA-256), or when the cache records no pinned linker; else what differs.
    Only a pinned linker (the manifest names its toolchain.lock tag: macOS's
    patched ld64.lld) is checked; a distribution's ld.lld may be another
    build of the same release on this runner."""
    try:
        manifest: dict = json.loads((cache / 'manifest.json').read_text(encoding='utf-8'))
    except (OSError, ValueError):
        return None
    identity: object = manifest.get('linker')
    if not isinstance(identity, dict) or not identity.get('program_sha256') or not identity.get('tag'):
        return None
    program: str | None = cached_value(build, 'GUI_FORMS_LLD')
    if not program or not Path(program).is_file():
        return f'the cache was linked with {identity.get("name")} ({identity["tag"]}), and this ' \
               f'configure names no linker (GUI_FORMS_LLD {program})'
    digest = hashlib.sha256()
    with Path(program).open('rb') as stream:
        block: bytes
        for block in iter(lambda: stream.read(1 << 20), b''):
            digest.update(block)
    if digest.hexdigest() != identity['program_sha256'] or Path(program).name != identity.get('name'):
        return f'this configure links with {program} (sha256 {digest.hexdigest()}), not the cache\'s ' \
               f'{identity.get("name")} {identity["tag"]} (program sha256 {identity["program_sha256"]})'
    return None


OWN_RUNTIME_SETTINGS: tuple[str, ...] = ('GUI_FORMS_OWN_RUNTIME_SOURCE', 'GUI_FORMS_OWN_RUNTIME_PREFIX',
                                         'GUI_FORMS_LIBCXX_PREFIX')

# The clang resource directory a test cache's flags name: on Windows the own
# runtime's toolchain file passes -nostdinc and names clang's resource headers
# again (gui_forms cmake/llvm-windows-msvc-own.cmake), so the recorded flags
# carry GUI.Forms' CI's toolchain
# (D:/a/gui_forms/gui_forms/.toolchain/windows-<arch>-<digest>/llvm/lib/clang/23).
# libc++'s stddef.h reaches clang's through #include_next; without it the
# build fails with "'stddef.h' file not found".
RECORDED_RESOURCE_DIR: re.Pattern[str] = re.compile(r'[^"\s]*/lib/clang/\d+(?=/include\b)')


def local_resource_dir() -> str | None:
    """This machine's clang resource directory (clang -print-resource-dir,
    with the compiler CXX names), or None when the compiler cannot say."""
    compiler: str | None = shutil.which(os.environ.get('CXX') or 'clang++')
    if compiler is None:
        return None
    completed: subprocess.CompletedProcess[str] = subprocess.run([compiler, '-print-resource-dir'], check=False,
                                                                 capture_output=True, text=True)
    directory: str = completed.stdout.strip()
    if completed.returncode != 0 or not directory:
        return None
    return Path(directory).as_posix()


def local_settings(cache: Path, build: Path) -> Path:
    """The cache's settings.cmake for this machine, written into build: the
    recorded runtime prefix becomes GUI_FORMS_LLVM_RUNTIME (when set), the own
    runtime's locations the ones tools/own_runtime.py set, a recorded clang
    resource directory that is not here this compiler's, and the file's own
    directory stays the cache's (its toolchain file is read from there).

    The settings pass the C++ flags with the runtime's absolute paths, which
    override what the toolchain file would derive from this machine's runtime."""
    text: str = (cache / 'settings.cmake').read_text(encoding='utf-8')
    text = text.replace('${CMAKE_CURRENT_LIST_DIR}', cache.as_posix())
    # The linker, by identity: the toolchain file finds the pinned lld here.
    lld_settings: int
    text, lld_settings = without_lld_flags(text)
    if lld_settings:
        print(f'ci_tests: the cache names gui_forms CI\'s linker in {lld_settings} link setting(s); the toolchain '
              'file adds the pinned lld it finds here', flush=True)
    runtime: str | None = os.environ.get('GUI_FORMS_LLVM_RUNTIME')
    if runtime:
        local: str = Path(runtime).as_posix()
        recorded: set[str] = set(RECORDED_RUNTIME.findall(text))
        prefix: str
        for prefix in sorted(recorded):
            if prefix != local:
                print(f'ci_tests: the cache names the runtime {prefix}; using {local}', flush=True)
                text = text.replace(prefix, local)
    # Windows: the own runtime's three locations (gui_forms
    # tools/own_runtime.py build, which sets them here too), wherever the
    # settings name the ones GUI.Forms' CI built with.
    name: str
    for name in OWN_RUNTIME_SETTINGS:
        own: str | None = os.environ.get(name)
        found: re.Match[str] | None = re.search(r'^set\(' + name + r' "([^"]*)"', text, re.MULTILINE)
        if own and found is not None and found.group(1) and found.group(1) != Path(own).as_posix():
            print(f'ci_tests: the cache names {name} {found.group(1)}; using {Path(own).as_posix()}', flush=True)
            text = text.replace(found.group(1), Path(own).as_posix())
    # The resource directory, when the recorded one is not on this machine.
    recorded_resource: set[str] = {directory for directory in RECORDED_RESOURCE_DIR.findall(text)
                                   if not (Path(directory) / 'include' / 'stddef.h').is_file()}
    if recorded_resource:
        resource: str | None = local_resource_dir()
        directory: str
        for directory in sorted(recorded_resource):
            if resource is None:
                print(f'ci_tests: the cache names the clang resource directory {directory}, which is not here, '
                      'and the compiler reports none', flush=True)
            elif directory != resource:
                print(f'ci_tests: the cache names the clang resource directory {directory}; using {resource}',
                      flush=True)
                text = text.replace(directory, resource)
    # A cross build's host tools (gui_forms cmake/HostTools.cmake): the
    # environment's GUI_FORMS_HOST_TOOLS_DIR, when set, replaces the native
    # build the cache recorded (or names one the cache lacks).
    host_tools: str | None = os.environ.get('GUI_FORMS_HOST_TOOLS_DIR')
    if host_tools:
        local_tools: str = Path(host_tools).as_posix()
        line: str = f'set(GUI_FORMS_HOST_TOOLS_DIR "{local_tools}" CACHE PATH "gui_forms test cache setting")'
        recorded_tools: re.Match[str] | None = re.search(r'^set\(GUI_FORMS_HOST_TOOLS_DIR "([^"]*)".*$', text,
                                                         re.MULTILINE)
        if recorded_tools is None:
            text = text.rstrip('\n') + '\n' + line + '\n'
        elif recorded_tools.group(1) != local_tools:
            print(f'ci_tests: the cache names GUI_FORMS_HOST_TOOLS_DIR {recorded_tools.group(1)}; using {local_tools}',
                  flush=True)
            text = text[:recorded_tools.start()] + line + text[recorded_tools.end():]
    path: Path = build / 'gui_forms_test_cache_settings.cmake'
    build.mkdir(parents=True, exist_ok=True)
    path.write_text(text, encoding='utf-8')
    return path


def parse_shard(text: str) -> tuple[int, int]:
    """(K, N) from "K/N", with 1 <= K <= N; ValueError otherwise."""
    parts: list[str] = text.split('/')
    if len(parts) != 2 or not parts[0].isdigit() or not parts[1].isdigit():
        raise ValueError(f'a shard is K/N, such as 1/3, not {text!r}')
    index: int = int(parts[0])
    count: int = int(parts[1])
    if count < 1 or index < 1 or index > count:
        raise ValueError(f'shard {text}: K must be 1 to N')
    shard: tuple[int, int] = (index, count)
    return shard


def command_objects(commands: str) -> list[str]:
    """The object outputs (`-o` values with an object suffix) of `ninja -t commands` output, sorted, once each."""
    objects: set[str] = set()
    line: str
    for line in commands.splitlines():
        words: list[str]
        try:
            # Not POSIX mode: a Windows command's backslashes stay as they are.
            words = shlex.split(line, posix=False)
        except ValueError:
            # A command shlex cannot split (an unbalanced quote) is no compile.
            continue
        index: int
        for index in range(len(words) - 1):
            output: str = words[index + 1].strip('"')
            if words[index] == '-o' and output.endswith(OBJECT_SUFFIXES):
                objects.add(output)
    result: list[str] = sorted(objects)
    return result


def command_sources(commands: str) -> dict[str, str]:
    """Each object's source (the `-c` value) in `ninja -t commands` output, for the commands that name both."""
    sources: dict[str, str] = {}
    line: str
    for line in commands.splitlines():
        words: list[str]
        try:
            words = shlex.split(line, posix=False)
        except ValueError:
            continue
        output: str | None = None
        source: str | None = None
        index: int
        for index in range(len(words) - 1):
            if words[index] == '-o' and words[index + 1].strip('"').endswith(OBJECT_SUFFIXES):
                output = words[index + 1].strip('"')
            elif words[index] == '-c':
                source = words[index + 1].strip('"')
        if output is not None and source is not None:
            sources[output] = source
    return sources


def object_weights(build: Path, sources: dict[str, str]) -> dict[str, int]:
    """Each object's cost estimate: its source's size in bytes (a path relative
    to build is taken from there), or the median of the known sizes when the
    source cannot be read."""
    sizes: dict[str, int] = {}
    unknown: list[str] = []
    item: tuple[str, str]
    for item in sources.items():
        path: Path = Path(item[1])
        if not path.is_absolute():
            path = build / path
        try:
            sizes[item[0]] = max(1, path.stat().st_size)
        except OSError:
            unknown.append(item[0])
    known: list[int] = sorted(sizes.values())
    fallback: int = known[len(known) // 2] if known else 1
    name: str
    for name in unknown:
        sizes[name] = fallback
    return sizes


def shard_objects(objects: list[str], index: int, count: int, weights: dict[str, int] | None = None) -> list[str]:
    """Shard index of count (1-based) of the objects, sorted.

    Without weights: every count-th object of the sorted list, starting at the
    index-th. With weights (gui_forms_tests#12: one Windows shard of three ran
    20 minutes against 17 and 19): the heaviest object first to the lightest
    shard, ties to the lower shard; an object without a weight weighs 1.
    Every shard computes the same deal, so together they cover each object
    once."""
    ordered: list[str] = sorted(objects)
    if weights is None:
        dealt: list[str] = ordered[index - 1::count]
        return dealt
    loads: list[int] = [0] * count
    chosen: list[str] = []
    name: str
    for name in sorted(ordered, key=lambda candidate: (-weights.get(candidate, 1), candidate)):
        lightest: int = min(range(count), key=lambda shard: (loads[shard], shard))
        loads[lightest] += weights.get(name, 1)
        if lightest == index - 1:
            chosen.append(name)
    result: list[str] = sorted(chosen)
    return result


def command_batches(prefix: list[str], items: list[str], limit: int = COMMAND_LINE_LIMIT) -> list[list[str]]:
    """prefix followed by items, split into commands whose joined length
    stays within limit; each command holds at least one item."""
    batches: list[list[str]] = []
    current: list[str] = []
    base: int = len(' '.join(prefix))
    length: int = base
    item: str
    for item in items:
        if current and length + 1 + len(item) > limit:
            batches.append([*prefix, *current])
            current = []
            length = base
        current.append(item)
        length += 1 + len(item)
    if current:
        batches.append([*prefix, *current])
    return batches


def compile_shard(build: Path, index: int, count: int, jobs: int, limits: step_watchdog.Phase) -> int:
    """Compiles shard index of count of build's objects (ninja -k 0, under
    limits); 0 when every compile passed, else the first failing status, or
    the watchdog's status at once on a trip."""
    ninja: str = cached_value(build, 'CMAKE_MAKE_PROGRAM') or 'ninja'
    commands: str = subprocess.check_output([ninja, '-C', str(build), '-t', 'commands', 'all'], text=True,
                                            encoding='utf-8', errors='replace')
    objects: list[str] = command_objects(commands)
    chosen: list[str] = shard_objects(objects, index, count, object_weights(build, command_sources(commands)))
    print(f'ci_tests: compile shard {index}/{count}: {len(chosen)} of the {len(objects)} objects', flush=True)
    status: int = 0
    batch: list[str]
    for batch in command_batches([ninja, '-C', str(build), '-k', '0', '-j', str(jobs)], chosen):
        try:
            run_supervised(batch, limits)
        except subprocess.CalledProcessError as error:
            if error.returncode == step_watchdog.WATCHDOG_STATUS:
                return error.returncode
            status = status or error.returncode or 1
    return status


def write_file_api_query(build: Path) -> None:
    """Asks CMake's file API for the code model at the next configure."""
    query: Path = build / '.cmake' / 'api' / 'v1' / 'query' / 'codemodel-v2'
    query.parent.mkdir(parents=True, exist_ok=True)
    query.touch()


def source_targets(build: Path) -> dict[str, set[str]]:
    """Each source file (repository-relative) and the targets compiling it."""
    reply: Path = build / '.cmake' / 'api' / 'v1' / 'reply'
    indexes: list[Path] = sorted(reply.glob('index-*.json'))
    if not indexes:
        raise RuntimeError('the configure wrote no file API reply')
    index: dict = json.loads(indexes[-1].read_text(encoding='utf-8'))
    codemodel_file: str = index['reply']['codemodel-v2']['jsonFile']
    codemodel: dict = json.loads((reply / codemodel_file).read_text(encoding='utf-8'))
    mapping: dict[str, set[str]] = {}
    configuration: dict = codemodel['configurations'][0]
    entry: dict
    for entry in configuration['targets']:
        target: dict = json.loads((reply / entry['jsonFile']).read_text(encoding='utf-8'))
        source: dict
        for source in target.get('sources', []):
            path: Path = Path(source['path'])
            if path.is_absolute():
                try:
                    path = path.relative_to(ROOT)
                except ValueError:
                    continue
            mapping.setdefault(path.as_posix(), set()).add(target['name'])
    return mapping


def select(build: Path, base: str) -> tuple[list[str], list[str]] | None:
    """The programs to build and the test names to run for the changes since
    base, or None for the whole suite."""
    changes: list[str] | None = changed_files(base)
    if changes is None:
        print('selection: the changes are unknown; the whole suite', flush=True)
        return None
    if not changes:
        print('selection: nothing changed; the whole suite', flush=True)
        return None
    mapping: dict[str, set[str]] = source_targets(build)
    programs: set[str] = set()
    path: str
    for path in changes:
        if Path(path).suffix not in SOURCE_SUFFIXES or path not in mapping:
            print(f'selection: {path} is not a test program\'s source; the whole suite', flush=True)
            return None
        target: str
        for target in mapping[path]:
            # A program merged into a runner compiles as <program>_objects
            # (cmake/TestRunners.cmake); the program target is its launcher.
            programs.add(target[:-len('_objects')] if target.endswith('_objects') else target)
    listing: dict = json.loads(subprocess.run(['ctest', '--test-dir', str(build), '--show-only=json-v1'],
                                              check=True, capture_output=True, text=True).stdout)
    tests: list[str] = []
    test: dict
    for test in listing.get('tests', []):
        command: list[str] = test.get('command', [])
        names: set[str] = {Path(part).stem for part in command}
        if names & programs:
            tests.append(test['name'])
    print(f'selection: {len(programs)} programs, {len(tests)} tests: {", ".join(sorted(programs))}', flush=True)
    return sorted(programs), tests


def ctest_command(build: Path, test_jobs: int, names: list[str] | None, regex: str | None,
                  exclude_labels: str | None, junit: str) -> list[str]:
    """The ctest run over build: the selected names when a selection chose
    them, else --tests' regex, else every test; -LE exclude_labels."""
    command: list[str] = ['ctest', '--test-dir', str(build), '--output-on-failure',
                          '--timeout', str(TEST_TIMEOUT_SECONDS),
                          '--parallel', str(test_jobs), '--output-junit', junit]
    if names is not None:
        command.extend(['-R', '^(' + '|'.join(names) + ')$'])
    elif regex:
        command.extend(['-R', regex])
    if exclude_labels:
        command.extend(['-LE', exclude_labels])
    return command


def linux_target(platform: str) -> str | None:
    """The GUI_FORMS_LINUX_TARGET of a Linux platform label (linux-arm64: arm64), else None."""
    if not platform.startswith('linux-'):
        return None
    return platform[len('linux-'):]


def run_packed(pack: Path, arguments: argparse.Namespace) -> int:
    """--run-pack: unpacks pack (run_pack.unpack) and runs ctest over the selection it names."""
    try:
        manifest: dict = run_pack.unpack(pack.resolve(), arguments.platform)
    except (OSError, ValueError, run_pack.PackRefused) as error:
        print(f'ci_tests: --run-pack: {error}', file=sys.stderr)
        return 1
    build: Path = ROOT / str(manifest['build'])
    names: list[str] | None = manifest.get('tests')
    if names is not None and not names:
        print('ci_tests: the pack selects no test', flush=True)
        return 0
    started: float = time.monotonic()
    try:
        run_supervised(ctest_command(build, arguments.test_jobs, names, arguments.tests, arguments.exclude_labels,
                                     arguments.junit),
                       phase('tests', started, arguments.test_budget, arguments.stall, arguments.deadline,
                             (step_watchdog.CTEST_FINISHED,)))
    except subprocess.CalledProcessError as error:
        return error.returncode or 1
    print(f'ci_tests: tests {time.monotonic() - started:.0f}s ({manifest["platform"]} pack of {manifest["revision"]})',
          flush=True)
    return 0


def main(argv: list[str] | None = None) -> int:
    parser: argparse.ArgumentParser = argparse.ArgumentParser(description=__doc__.splitlines()[0])
    parser.add_argument('--platform', default=fetch_test_cache.host_label())
    parser.add_argument('--kind', choices=('normal', 'sanitize'), default='normal')
    parser.add_argument('--archive', type=Path, help='a packed cache on disk (fetch_test_cache.py --archive)')
    parser.add_argument('--unpinned', action='store_true', help='accept an --archive the lock does not name')
    parser.add_argument('--build-dir', type=Path)
    parser.add_argument('--jobs', type=int, default=os.cpu_count() or 4)
    parser.add_argument('--test-jobs', type=int, default=4)
    parser.add_argument('--changed', metavar='BASE', help='build and run only what the changes since BASE select')
    parser.add_argument('--all', action='store_true', help='the whole suite, whatever --changed says')
    parser.add_argument('--tests', metavar='REGEX', help='ctest -R')
    parser.add_argument('--exclude-labels', metavar='REGEX', help='ctest -LE')
    parser.add_argument('--no-test', action='store_true', help='configure and build only')
    parser.add_argument('--junit', default='ctest-junit.xml', metavar='NAME',
                        help='ctest --output-junit, in the build tree')
    parser.add_argument('--cross-pack', type=Path, metavar='FILE',
                        help='cross-compile for --platform and pack the build for its test host instead of testing')
    parser.add_argument('--also-build', action='append', default=[], metavar='TARGET',
                        help='with --cross-pack: a target to build and pack beside the selection')
    parser.add_argument('--run-pack', type=Path, metavar='FILE',
                        help="run the tests of a pack --cross-pack wrote (this host's platform), building nothing")
    parser.add_argument('--compile-shard', metavar='K/N',
                        help="configure, compile shard K of N of the tree's objects into ccache and stop")
    parser.add_argument('--build-budget', type=float, default=BUILD_BUDGET_MINUTES, metavar='MINUTES',
                        help='watchdog: the configure and build together')
    parser.add_argument('--test-budget', type=float, default=TEST_BUDGET_MINUTES, metavar='MINUTES',
                        help='watchdog: the ctest run')
    parser.add_argument('--stall', type=float, default=STALL_MINUTES, metavar='MINUTES',
                        help='watchdog: the longest a step may go without progress')
    parser.add_argument('--deadline', type=deadline_argument,
                        default=deadline_argument(os.environ.get(DEADLINE_VARIABLE)),
                        metavar='EPOCH', help=f'watchdog: no step runs past this time (default ${DEADLINE_VARIABLE})')
    arguments: argparse.Namespace = parser.parse_args(argv)
    if arguments.run_pack is not None:
        if arguments.cross_pack is not None or arguments.compile_shard is not None or arguments.no_test:
            parser.error('--run-pack runs a pack and builds nothing: no --cross-pack, --compile-shard or --no-test')
        return run_packed(arguments.run_pack, arguments)
    if arguments.cross_pack is not None:
        if arguments.platform == fetch_test_cache.host_label():
            parser.error(f'--cross-pack builds for another platform than this host ({arguments.platform})')
        if arguments.compile_shard is not None or arguments.no_test or arguments.kind != 'normal':
            parser.error('--cross-pack packs a normal build: no --compile-shard, --no-test or --kind')
    elif arguments.also_build:
        parser.error('--also-build goes with --cross-pack')
    shard: tuple[int, int] | None = None
    if arguments.compile_shard is not None:
        try:
            shard = parse_shard(arguments.compile_shard)
        except ValueError as error:
            parser.error(str(error))
    started: float = time.monotonic()
    suffix: str = '' if arguments.kind == 'normal' else '-' + arguments.kind
    build: Path = (arguments.build_dir or ROOT / '.build' / (arguments.platform + suffix)).resolve()
    try:
        cache: Path = fetch_test_cache.fetch(fetch_test_cache.Lock(fetch_test_cache.LOCK), arguments.platform,
                                             arguments.kind, (ROOT / '.cache' / 'test-cache').resolve(),
                                             arguments.archive, arguments.unpinned)
        harness: Path = place_harness(cache)
    except (OSError, ValueError, KeyError) as error:
        print(f'ci_tests: {error}', file=sys.stderr)
        return 1
    print(f'ci_tests: test cache {cache}, template_harness {harness}', flush=True)
    write_file_api_query(build)
    configure: list[str] = ['cmake', '-S', str(ROOT), '-B', str(build), '-G', 'Ninja',
                            '-C', str(local_settings(cache, build)), '-DGUI_FORMS_TEST_CACHE=' + cache.as_posix()]
    if arguments.platform.startswith('windows'):
        # A link map beside every image (gui_forms cmake/llvm-windows-msvc-own.cmake),
        # for the workflow's evidence step: the images hold only the own runtime. A
        # link option: the compiled objects, and so the compile shards' hits, are the same.
        configure.append('-DGUI_FORMS_LINK_MAP=ON')
    target: str | None = linux_target(arguments.platform)
    if arguments.cross_pack is not None and target is not None:
        # The target the cache's toolchain file reads (gui_forms
        # cmake/llvm-linux-target.cmake), also for a cache that records none.
        configure.append('-DGUI_FORMS_LINUX_TARGET=' + target)
    launcher: str | None = shutil.which('ccache')
    if launcher:
        configure.extend(f'-DCMAKE_{language}_COMPILER_LAUNCHER={launcher}' for language in ('C', 'CXX', 'OBJCXX'))
    configure_started: float = time.monotonic()
    try:
        run_supervised(configure, phase('configure', configure_started, arguments.build_budget, arguments.stall,
                                        arguments.deadline, ()))
        linker_difference: str | None = check_linker(cache, build)
        if linker_difference is not None:
            print(f'ci_tests: {linker_difference}', file=sys.stderr)
            return 1
        configured: float = time.monotonic()
        if shard is not None:
            shard_status: int = compile_shard(build, shard[0], shard[1], arguments.jobs,
                                              phase('compile shard', configure_started, arguments.build_budget,
                                                    arguments.stall, arguments.deadline,
                                                    (step_watchdog.NINJA_PROGRESS,)))
            print(f'ci_tests: configure {configured - started:.0f}s, compile shard '
                  f'{time.monotonic() - configured:.0f}s', flush=True)
            return shard_status
        selection: tuple[list[str], list[str]] | None = None
        if arguments.changed and not arguments.all:
            selection = select(build, arguments.changed)
        build_command: list[str] = ['cmake', '--build', str(build), '--parallel', str(arguments.jobs)]
        if selection is not None:
            if not selection[0]:
                print('ci_tests: no test program selected', flush=True)
                if arguments.cross_pack is not None:
                    run_pack.write(arguments.cross_pack.resolve(), arguments.platform, build, cache, [])
                return 0
            build_command.extend(['--target', *selection[0], *arguments.also_build])
        elif arguments.also_build:
            build_command.extend(['--target', 'all', *arguments.also_build])
        # Ninja keeps going past a failed command (-k 0), so one run reports
        # every error rather than the first (owner, 2026-11-17).
        build_command.extend(['--', '-k', '0'])
        run_supervised(build_command, phase('build', configure_started, arguments.build_budget, arguments.stall,
                                            arguments.deadline, (step_watchdog.NINJA_PROGRESS,)))
        built: float = time.monotonic()
        print(f'ci_tests: configure {configured - started:.0f}s, build {built - configured:.0f}s', flush=True)
        if arguments.no_test:
            return 0
        if arguments.cross_pack is not None:
            names: list[str] | None = selection[1] if selection is not None else None
            if names is None and arguments.tests:
                print('ci_tests: --cross-pack packs a selection or the whole suite; --tests goes to --run-pack',
                      file=sys.stderr)
                return 1
            run_pack.write(arguments.cross_pack.resolve(), arguments.platform, build, cache, names)
            return 0
        test_command: list[str] = ctest_command(build, arguments.test_jobs,
                                                selection[1] if selection is not None else None, arguments.tests,
                                                arguments.exclude_labels, arguments.junit)
        run_supervised(test_command, phase('tests', time.monotonic(), arguments.test_budget, arguments.stall,
                                           arguments.deadline, (step_watchdog.CTEST_FINISHED,)))
        print(f'ci_tests: tests {time.monotonic() - built:.0f}s', flush=True)
    except subprocess.CalledProcessError as error:
        return error.returncode or 1
    except run_pack.PackRefused as error:
        print(f'ci_tests: --cross-pack: {error}', file=sys.stderr)
        return 1
    return 0


if __name__ == '__main__':
    sys.exit(main())
