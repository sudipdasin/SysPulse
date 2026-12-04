#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-3.0-or-later
"""Build and test the complete native workspace locally; never install or publish."""
import argparse
import json
import os
from pathlib import Path
import re
import shutil
import subprocess
import sys
import xml.etree.ElementTree as ET

# Retain this floor until a separately reviewed test migration replaces it.
REQUIRED = set('''native-metrics native-inspection native-runtime native-device-rates
native-health native-dashboard-x11 native-actions native-startup native-maintenance
native-system-tools native-helper-invalid native-apt-plan native-package-helper-invalid
native-administration native-backup native-desktop-report native-diagnostics-parity
native-deep-storage native-task-view native-diagnostic-learning native-gui-layout
native-gui-search native-gui-palette native-admin-request native-update-policy
native-admin-session native-update-check native-update-transaction native-update-helper-invalid native-update-schedule native-recovery-baseline native-mount-health'''.split())


def output(*cmd):
    return subprocess.check_output(cmd, text=True, timeout=120).strip()


def logged(log, *cmd):
    with log.open('w') as f:
        subprocess.run(cmd, stdout=f, stderr=subprocess.STDOUT, check=True, timeout=900)


def inventory(data):
    names = [test['name'] for test in data['tests']]
    if len(names) != len(set(names)) or not REQUIRED <= set(names):
        raise ValueError('Required CTest suites missing or duplicated: ' + ', '.join(sorted(REQUIRED-set(names))))
    return set(names)


def verify_results(path, names):
    cases = list(ET.parse(path).getroot().iter('testcase'))
    actual = [case.get('name') for case in cases]
    if len(actual) != len(names) or set(actual) != names:
        raise ValueError('CTest JUnit inventory differs from configured inventory.')
    for case in cases:
        if case.get('status') not in (None, 'run') or any(case.find(tag) is not None for tag in ('failure', 'error', 'skipped')):
            raise ValueError('CTest failed, disabled or skipped: ' + str(case.get('name')))
    return len(cases)


def main():
    p = argparse.ArgumentParser(description=__doc__)
    p.add_argument('destination', type=Path, help='New build/evidence directory outside source')
    p.add_argument('--mode', choices=('release', 'ubsan', 'both'), default='both')
    p.add_argument('--jobs', type=int, choices=(1, 2), default=1)
    a = p.parse_args()
    if os.getuid() == 0 or os.geteuid() != os.getuid():
        p.error('Run as an ordinary user, preferably in a disposable development account.')
    os.umask(0o077)
    root = Path(__file__).resolve().parents[2]
    env = {k:v for k,v in os.environ.items() if not k.startswith('GIT_')}
    env.update(PATH='/usr/bin:/bin', LC_ALL='C', GIT_CONFIG_GLOBAL='/dev/null', GIT_CONFIG_NOSYSTEM='1', GIT_NO_REPLACE_OBJECTS='1', GIT_OPTIONAL_LOCKS='0', PYTHONDONTWRITEBYTECODE='1')
    os.environ.clear(); os.environ.update(env)
    try:
        for exe in ('git', 'cmake', 'ctest', 'g++', 'readelf', 'xvfb-run', 'xauth', 'gpgv', 'dpkg-deb', 'pkg-config'):
            if not shutil.which(exe):
                raise ValueError('Missing existing prerequisite: ' + exe)
        if output('git','-C',str(root),'rev-parse','--show-toplevel') != str(root):
            raise ValueError('Source root is not an exact checkout.')
        def git(*args):
            return output('git','-C',str(root),'-c','core.fsmonitor=false',*args)
        if git('status','--porcelain=v1','--untracked-files=all'):
            raise ValueError('Commit reviewed changes or use a new clean checkout before the gate.')
        tree = git('rev-parse','HEAD^{tree}')
        native = git('rev-parse','HEAD:native-core')
        dest = a.destination.absolute()
        if os.path.lexists(dest) or dest.resolve().is_relative_to(root):
            raise ValueError('New external evidence directory required; existing paths are never overwritten.')
        dest.mkdir(mode=0o700)
        (dest/'source.txt').write_text(f'commit={git("rev-parse","HEAD")}\ntree={tree}\nnative={native}\n')
        logged(dest/'fsck.log','git','-C',str(root),'fsck','--full','--strict')
        for mode in ('release','ubsan') if a.mode == 'both' else (a.mode,):
            b=dest/mode; b.mkdir()
            flags='-Wall -Wextra -Wpedantic -Werror'
            if mode=='ubsan': flags+=' -fsanitize=undefined -fno-sanitize-recover=undefined'
            logged(b/'configure.log','cmake','-S',str(root/'native-core'),'-B',str(b/'build'),'-DCMAKE_CXX_COMPILER=/usr/bin/g++','-DCMAKE_BUILD_TYPE='+('Release' if mode=='release' else 'RelWithDebInfo'),'-DCMAKE_CXX_FLAGS='+flags,'-DBUILD_TESTING=ON','-DSYSPULSE_NATIVE_X11=ON','-DSYSPULSE_GUI_CAIRO=ON')
            build=b/'build'
            data=json.loads(output('ctest','--test-dir',str(build),'--show-only=json-v1'))
            names=inventory(data)
            (b/'inventory.json').write_text(json.dumps(sorted(names),indent=2)+'\n')
            logged(b/'build.log','cmake','--build',str(build),'--parallel',str(a.jobs))
            deps=output('readelf','-d',str(build/'syspulse-dashboard-x11'))
            if not re.search(r'\[libcairo\.so(?:\.[^\]]+)?\]',deps):
                raise ValueError('Native Cairo dashboard dependency missing; fallback is not the full gate.')
            logged(b/'ctest.log','ctest','--test-dir',str(build),'--output-on-failure','--no-tests=error','--output-junit',str(b/'results.xml'))
            count=verify_results(b/'results.xml',names)
            print(f'{mode}: {count}/{count} CTest suites passed, including X11 smoke and Cairo link.',flush=True)
        if git('rev-parse','HEAD^{tree}') != tree or git('status','--porcelain=v1','--untracked-files=all'):
            raise ValueError('Source changed during validation.')
        print('Local native workspace gate passed. No physical desktop, production update, or release approval implied.')
        return 0
    except (OSError,ValueError,RuntimeError,KeyError,ET.ParseError,subprocess.SubprocessError) as e:
        print('BLOCKED:',str(e),file=sys.stderr)
        return 1

if __name__=='__main__':
    sys.exit(main())
