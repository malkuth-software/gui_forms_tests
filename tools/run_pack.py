#!/usr/bin/env python3
"""A run pack: the tests a build host cross-compiled, for the test host that runs them.

The Linux build host (the NUC) cross-compiles the linux-arm64 suite
against the linux-arm64 test cache and packs what a run reads
(ci_tests.py --cross-pack); the arm64 test host (the Raspberry Pi 4,
which never compiles) fetches the pack from the build host's pack store
(template_harness runner/gf-pack) and runs ctest over it
(ci_tests.py --run-pack).

A pack is a tar.gz of paths under this checkout, MANIFEST first:

    .ci/run-pack/PACK.json    schema, platform, revision, root, build,
                              cache, the ctest selection
    .build/<platform>/        the build tree, without objects, static
                              archives, ninja's dependency log or CMake's
                              scratch (CMakeFiles/)
    .cache/test-cache/<dir>/  the unpacked test cache, without its static
                              archives and objects (the programs are linked),
                              and template_harness's history

The build tree's test files name absolute paths (the programs, this
checkout's fixtures), so a pack runs only at the same checkout path: both
runners keep the job workspace at the same absolute path (template_harness
runner/rpi/README.md). A pack runs only on its platform, at its revision and
at its root; anything else is refused before anything is unpacked.
"""
from __future__ import annotations

import json
import os
from pathlib import Path
import subprocess
import tarfile

ROOT: Path = Path(__file__).resolve().parents[1]
MANIFEST: str = '.ci/run-pack/PACK.json'
SCHEMA: int = 1
# What no run reads: objects, static archives (the programs are linked),
# ninja's dependency log, CMake's scratch, a git directory.
SKIPPED_SUFFIXES: tuple[str, ...] = ('.o', '.obj', '.a', '.ninja_deps')
SKIPPED_PARTS: frozenset[str] = frozenset({'CMakeFiles', '.git'})


class PackRefused(Exception):
    """A pack this host must not run, and why."""


def revision(root: Path = ROOT) -> str:
    """The commit `root` has checked out."""
    completed: subprocess.CompletedProcess[str] = subprocess.run(['git', '-C', str(root), 'rev-parse', 'HEAD'],
                                                                 capture_output=True, text=True, check=False)
    if completed.returncode != 0:
        raise PackRefused(f'{root} is no git checkout: {completed.stderr.strip()}')
    return completed.stdout.strip()


def relative(path: Path, root: Path) -> str:
    """path as a name under root; PackRefused when it lies outside."""
    try:
        return path.resolve().relative_to(root.resolve()).as_posix()
    except ValueError as error:
        raise PackRefused(f'{path} is outside {root}') from error


def skipped(member: tarfile.TarInfo) -> tarfile.TarInfo | None:
    """The member, or None for what no run reads."""
    if member.name.endswith(SKIPPED_SUFFIXES):
        return None
    if SKIPPED_PARTS.intersection(member.name.split('/')):
        return None
    return member


def write(out: Path, platform: str, build: Path, cache: Path, tests: list[str] | None,
          root: Path = ROOT) -> dict:
    """Packs build and cache into out with the manifest; returns the manifest.

    tests: the ctest names a selection chose (an empty list runs nothing), or
    None for the whole suite."""
    if not (build / 'CTestTestfile.cmake').is_file():
        raise PackRefused(f'{build} holds no CTestTestfile.cmake; configure and build first')
    manifest: dict = {'schema': SCHEMA, 'platform': platform, 'revision': revision(root),
                      'root': root.resolve().as_posix(), 'build': relative(build, root),
                      'cache': relative(cache, root), 'tests': tests}
    manifest_path: Path = root / MANIFEST
    manifest_path.parent.mkdir(parents=True, exist_ok=True)
    manifest_path.write_text(json.dumps(manifest, indent=2) + '\n', encoding='utf-8')
    out.parent.mkdir(parents=True, exist_ok=True)
    archive: tarfile.TarFile
    with tarfile.open(out, 'w:gz', compresslevel=1) as archive:
        archive.add(manifest_path, arcname=MANIFEST)
        name: str
        for name in (manifest['build'], manifest['cache']):
            archive.add(root / name, arcname=name, filter=skipped)
    print(f'run_pack: {platform} tests of {manifest["revision"]} in {out} ({out.stat().st_size / 2**20:.1f} MiB)',
          flush=True)
    return manifest


def read_manifest(pack: Path) -> dict:
    """The manifest of pack, read without unpacking anything else."""
    archive: tarfile.TarFile
    with tarfile.open(pack, 'r:gz') as archive:
        try:
            member: tarfile.TarInfo = archive.getmember(MANIFEST)
        except KeyError as error:
            raise PackRefused(f'{pack.name} holds no {MANIFEST}') from error
        stream = archive.extractfile(member)
        if stream is None:
            raise PackRefused(f'{pack.name}: {MANIFEST} is no file')
        return json.loads(stream.read().decode('utf-8'))


def check(manifest: dict, platform: str, root: Path = ROOT) -> None:
    """PackRefused unless the manifest is of this schema, platform, revision and root."""
    if manifest.get('schema') != SCHEMA:
        raise PackRefused(f'the pack is schema {manifest.get("schema")}, this reader {SCHEMA}')
    if manifest.get('platform') != platform:
        raise PackRefused(f'the pack is of {manifest.get("platform")}, this host {platform}')
    here: str = revision(root)
    if manifest.get('revision') != here:
        raise PackRefused(f'the pack is of {manifest.get("revision")}, the checkout {here}')
    if manifest.get('root') != root.resolve().as_posix():
        raise PackRefused(f'the pack was built at {manifest.get("root")}, this checkout is {root.resolve()}; its '
                          'test files name that path')


def unpack(pack: Path, platform: str, root: Path = ROOT) -> dict:
    """Checks pack (check) and unpacks it at root, unless the same pack is
    unpacked there already; returns the manifest."""
    manifest: dict = read_manifest(pack)
    check(manifest, platform, root)
    present: Path = root / MANIFEST
    if present.is_file() and json.loads(present.read_text(encoding='utf-8')) == manifest:
        return manifest
    archive: tarfile.TarFile
    with tarfile.open(pack, 'r:gz') as archive:
        # 'tar', not 'data': the build tree's symlinks (shared-library names)
        # and the programs' modes are kept; the names stay under root.
        archive.extractall(root, filter='tar')
    build: Path = root / str(manifest['build'])
    if not (build / 'CTestTestfile.cmake').is_file():
        raise PackRefused(f'the pack holds no {manifest["build"]}/CTestTestfile.cmake')
    os.utime(present)
    return manifest
