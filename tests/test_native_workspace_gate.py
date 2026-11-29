#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-3.0-or-later
import importlib.util
from pathlib import Path
import tempfile
import unittest

spec=importlib.util.spec_from_file_location('gate',Path(__file__).resolve().parents[1]/'tools/ci/test-native-workspace.py')
gate=importlib.util.module_from_spec(spec);spec.loader.exec_module(gate)

class Tests(unittest.TestCase):
    def test_required(self):
        self.assertEqual(gate.inventory({'tests':[{'name':n} for n in gate.REQUIRED]}),gate.REQUIRED)
    def test_extra(self):
        self.assertEqual(len(gate.inventory({'tests':[{'name':n} for n in gate.REQUIRED|{'extra'}]})),30)
    def test_missing(self):
        with self.assertRaises(ValueError):gate.inventory({'tests':[]})
    def test_duplicate(self):
        with self.assertRaises(ValueError):gate.inventory({'tests':[{'name':n} for n in list(gate.REQUIRED)+['native-health']]})
    def verify(self,body,names={'example'}):
        with tempfile.TemporaryDirectory() as d:
            p=Path(d)/'result.xml';p.write_text('<testsuite>'+body+'</testsuite>')
            return gate.verify_results(p,names)
    def test_pass(self): self.assertEqual(self.verify('<testcase name="example" status="run"/>'),1)
    def test_missing_result(self):
        with self.assertRaises(ValueError):self.verify('')
    def test_duplicate_result(self):
        with self.assertRaises(ValueError):self.verify('<testcase name="example"/><testcase name="example"/>')
    def test_failure(self):
        with self.assertRaises(ValueError):self.verify('<testcase name="example"><failure/></testcase>')
    def test_skip(self):
        with self.assertRaises(ValueError):self.verify('<testcase name="example"><skipped/></testcase>')
    def test_disabled(self):
        with self.assertRaises(ValueError):self.verify('<testcase name="example" status="notrun"/>')
    def test_error(self):
        with self.assertRaises(ValueError):self.verify('<testcase name="example"><error/></testcase>')

if __name__=='__main__':unittest.main(verbosity=2)
