#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-3.0-or-later
"""Recover or inspect an exact SysPulse integration checkout without destructive resets."""
import argparse
import hashlib
import os
from pathlib import Path
import re
import subprocess
import sys

BRANCH = 'integration/alpha39'
REMOTE = 'https://github.com/sudipdasin/SysPulse.git'
NATIVE_BRANCH = 'integration/native-functional-parity'
SNAPSHOT_BRANCH = 'repair/full-workspace'
MAX_BUNDLE = 128 * 1024 * 1024


def git(path, *args, timeout=30):
    env = {k: v for k, v in os.environ.items() if not k.startswith('GIT_')}
    env.update(PATH='/usr/bin:/bin', LC_ALL='C', GIT_CONFIG_NOSYSTEM='1',
               GIT_CONFIG_GLOBAL='/dev/null', GIT_TERMINAL_PROMPT='0',
               GIT_NO_REPLACE_OBJECTS='1', GIT_OPTIONAL_LOCKS='0')
    cmd = ['/usr/bin/git', '-C', str(path), '-c', 'core.hooksPath=/dev/null',
           '-c', 'core.fsmonitor=false', '-c', 'core.excludesFile=/dev/null',
           '-c', 'core.attributesFile=/dev/null', '-c', 'protocol.ext.allow=never',
           '-c', 'http.sslVerify=true',
           '-c', 'http.followRedirects=false', *args]
    result = subprocess.run(cmd, env=env, text=True, stdout=subprocess.PIPE,
                            stderr=subprocess.PIPE, timeout=timeout)
    if result.returncode:
        raise RuntimeError(f'Git {args[0]} failed (exit {result.returncode}): {result.stderr.strip()[:1000]}')
    return result.stdout.strip()


def inspect(path, pin, remote, branch=BRANCH, tree=None, native_tree=None):
    if path.is_symlink() or not path.is_dir():
        raise ValueError('Workspace must be an existing ordinary directory.')
    if git(path, 'rev-parse', '--show-toplevel') != str(path.resolve()):
        raise ValueError('Path is not the checkout root.')
    if git(path, 'rev-parse', '--is-shallow-repository') != 'false':
        raise ValueError('Shallow checkout: complete history required.')
    if remote is None:
        if git(path, 'remote'):
            raise ValueError('Offline snapshot must have no remotes; no changes made.')
    elif git(path, 'config', '--local', '--get', 'remote.origin.url') != remote:
        raise ValueError('Unexpected origin; no changes made.')
    if git(path, 'status', '--porcelain=v1', '--untracked-files=all'):
        raise ValueError('Workspace contains local changes; no changes made.')
    if git(path, 'rev-parse', 'HEAD') != pin:
        raise ValueError('HEAD differs from reviewed pin; no changes made.')
    if git(path, 'symbolic-ref', '--short', 'HEAD') != branch:
        raise ValueError('Not on the integration branch; no changes made.')
    if remote is not None and git(path, 'rev-parse', 'refs/remotes/origin/' + branch) != pin:
        raise ValueError('Local tracking ref differs from reviewed pin; no changes made.')
    verify_trees(path, 'HEAD', tree, native_tree)
    git(path, 'fsck', '--full', '--strict', '--no-dangling', timeout=120)


def verify_trees(path, ref, tree, native_tree):
    if tree and git(path, 'rev-parse', ref + '^{tree}') != tree:
        raise ValueError('Full source tree differs from reviewed tree.')
    if native_tree and git(path, 'rev-parse', ref + ':native-core') != native_tree:
        raise ValueError('Native source tree differs from reviewed tree.')
    if native_tree and git(path, 'cat-file', '-t', native_tree) != 'tree':
        raise ValueError('Native source is not a Git tree.')


def verify_bundle(path, digest):
    if path.is_symlink() or not path.is_file() or not 0 < path.stat().st_size <= MAX_BUNDLE:
        raise ValueError('Offline bundle must be an ordinary file of at most 128 MiB.')
    with path.open('rb') as f:
        h = hashlib.sha256()
        for block in iter(lambda: f.read(65536), b''):
            h.update(block)
    if h.hexdigest() != digest:
        raise ValueError('Offline bundle SHA256 differs from reviewed checksum.')


def create(path, pin, remote, local, branch=BRANCH, tree=None, native_tree=None, bundle=None):
    # Exclusive creation prevents overwriting even an empty existing directory.
    path.mkdir(mode=0o700, exist_ok=False)
    print('New workspace reserved:', path, flush=True)
    try:
        git(path, 'init', '--quiet', '--initial-branch=workspace-init')
        git(path, 'config', '--local', 'core.hooksPath', '/dev/null')
        if bundle is not None:
            ref = 'refs/heads/' + branch
            git(path, 'bundle', 'verify', str(bundle), timeout=120)
            git(path, '-c', 'protocol.file.allow=always', 'fetch', '--no-tags',
                '--no-recurse-submodules', str(bundle), ref + ':' + ref, timeout=180)
        else:
            ref = 'refs/remotes/origin/' + branch
            git(path, 'remote', 'add', '-t', branch, 'origin', remote)
            git(path, '-c', 'protocol.file.allow=' + ('always' if local else 'never'),
                'fetch', '--no-tags', '--no-recurse-submodules', 'origin',
                'refs/heads/' + branch + ':' + ref, timeout=180)
        if git(path, 'rev-parse', ref) != pin:
            raise ValueError('Source branch advanced or differs from reviewed pin; checkout refused.')
        verify_trees(path, ref, tree, native_tree)
        git(path, 'fsck', '--full', '--strict', '--no-dangling', timeout=120)
        if bundle is not None:
            git(path, 'switch', '--quiet', branch)
        else:
            git(path, 'switch', '--quiet', '--track', '-c', branch, 'origin/' + branch)
        inspect(path, pin, remote, branch, tree, native_tree)
    except (OSError, ValueError, RuntimeError, subprocess.SubprocessError):
        print('Incomplete new workspace retained for inspection; do not use it as a verified checkout.', file=sys.stderr)
        raise


def main():
    ap = argparse.ArgumentParser(description=__doc__)
    ap.add_argument('mode', choices=('create', 'check'))
    ap.add_argument('destination', type=Path)
    ap.add_argument('commit', help='Exact reviewed 40-character commit SHA')
    ap.add_argument('--native', action='store_true', help='Current native integration instead of legacy Alpha39')
    source = ap.add_mutually_exclusive_group()
    source.add_argument('--local-repo', type=Path, help='Trusted local repository instead of canonical HTTPS')
    source.add_argument('--offline-bundle', type=Path, help='Reviewed self-contained repair/full-workspace bundle; never configures a remote')
    ap.add_argument('--bundle-sha256', help='Independently reviewed SHA256 of offline bundle')
    ap.add_argument('--tree', help='Reviewed complete root tree SHA')
    ap.add_argument('--native-tree', help='Reviewed native-core tree SHA')
    a = ap.parse_args()
    if os.geteuid() == 0:
        ap.error('Run as an ordinary user.')
    if not re.fullmatch(r'[0-9a-f]{40}', a.commit):
        ap.error('Exact lowercase full commit SHA required.')
    for value in (a.tree, a.native_tree):
        if value is not None and not re.fullmatch(r'[0-9a-f]{40}', value):
            ap.error('Tree pins must be full lowercase Git SHA values.')
    if a.offline_bundle is not None:
        if not a.native or not a.tree or not a.native_tree or not re.fullmatch(r'[0-9a-f]{64}', a.bundle_sha256 or ''):
            ap.error('Offline restore requires --native, --tree, --native-tree and --bundle-sha256.')
    elif a.bundle_sha256:
        ap.error('--bundle-sha256 requires --offline-bundle.')
    os.umask(0o077)
    try:
        dest = a.destination.absolute()
        remote = REMOTE
        if a.local_repo is not None:
            remote = str(a.local_repo.resolve(strict=True))
            if not Path(remote).is_dir():
                raise ValueError('Local repository must be a directory.')
        branch = NATIVE_BRANCH if a.native else BRANCH
        bundle = None
        if a.offline_bundle is not None:
            bundle = a.offline_bundle.absolute()
            verify_bundle(bundle, a.bundle_sha256)
            remote = None
            branch = SNAPSHOT_BRANCH
        if a.mode == 'create':
            create(dest, a.commit, remote, a.local_repo is not None, branch, a.tree, a.native_tree, bundle)
        else:
            inspect(dest, a.commit, remote, branch, a.tree, a.native_tree)
        print('VERIFIED workspace:', dest)
        print('Reviewed commit:', a.commit)
        if bundle is not None:
            print('OFFLINE SNAPSHOT: no remotes configured; do not push synthetic history.')
        print('Local checkout integrity only; no build or release validation claimed.')
        return 0
    except (OSError, ValueError, RuntimeError, subprocess.SubprocessError) as e:
        print('BLOCKED:', str(e), file=sys.stderr)
        return 1


if __name__ == '__main__':
    sys.exit(main())
