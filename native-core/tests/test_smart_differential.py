#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-3.0-or-later
"""Native CLI vs the retained legacy evidence parser on bounded valid JSON."""
import json, pathlib, random, subprocess, sys
sys.path.insert(0, str(pathlib.Path(__file__).resolve().parents[2] / 'tools'))
from syspulse_smart_evidence import smart_result
binary = sys.argv[1]
rng = random.Random(36)
count = 0
def check(row, rc):
    global count
    raw = json.dumps(row)
    expected = smart_result(raw, 'ok' if rc == 0 else 'failed', False)
    actual = json.loads(subprocess.check_output([binary, '--smart-json', str(rc)], input=raw.encode(), timeout=3))
    assert expected == actual, (row, expected, actual)
    count += 1
for rc in range(256):
    check({'smartctl': {'exit_status': rc}, 'smart_status': {'passed': True}}, rc)
for _ in range(400):
    rc = rng.randrange(256)
    row = {'smartctl': {'exit_status': rc}, 'smart_status': {'passed': rng.choice([True, False])},
           'nvme_smart_health_information_log': {'critical_warning': rng.choice([0, 1, 255]), 'media_errors': rng.randrange(2**64)},
           'ata_smart_attributes': {'table': [{'id': i, 'raw': {'value': rng.choice([0, rng.randrange(100)])}} for i in rng.sample([5, 197, 198], rng.randrange(4))]},
           'serial_number': 'PRIVATE_SERIAL', 'device': {'name': '/dev/private'}}
    check(row, rc)
print(f'PASS: {count} native/legacy differential cases')
