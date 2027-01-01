#!/usr/bin/env python3
# Copyright (c) 2027 The GoByte Core developers
# Distributed under the MIT software license, see the accompanying
# file COPYING or http://www.opensource.org/licenses/mit-license.php.
"""Tests for the CI check of github-merge.py. Run this file to start them."""

import importlib.util
import os
import unittest

SCRIPT = os.path.join(os.path.dirname(os.path.realpath(__file__)), 'github-merge.py')
spec = importlib.util.spec_from_file_location('github_merge', SCRIPT)
github_merge = importlib.util.module_from_spec(spec)
spec.loader.exec_module(github_merge)


def check(name, conclusion, run_id=1, status='completed', app='github-actions'):
    return {'id': run_id, 'name': name, 'status': status, 'conclusion': conclusion, 'app': {'slug': app}}


def workflow(conclusion, run_id=1, status='completed', path=github_merge.CI_WORKFLOW):
    return {'id': run_id, 'path': path, 'status': status, 'conclusion': conclusion}


class FindCiProblemsTest(unittest.TestCase):
    def problems(self, checks=(), workflows=(workflow('success'),), statuses=()):
        return github_merge.find_ci_problems(list(checks), list(workflows), list(statuses))

    def test_success(self):
        checks = [check('test', 'success'), check('depends', 'skipped'), check('review', 'neutral')]
        self.assertEqual(self.problems(checks, statuses=[{'context': 'a', 'state': 'success'}]), [])

    def test_failed(self):
        for conclusion in ('failure', 'cancelled', 'timed_out', 'action_required', 'stale', 'startup_failure'):
            self.assertEqual(self.problems([check('test', conclusion)]), ['test: ' + conclusion])
            self.assertEqual(len(self.problems(workflows=[workflow(conclusion)])), 1)
        self.assertEqual(self.problems(statuses=[{'context': 'a', 'state': 'pending'}]), ['a: pending'])

    def test_running(self):
        self.assertEqual(self.problems([check('test', None, status='queued')]), ['test: not finished (queued)'])
        self.assertEqual(len(self.problems(workflows=[workflow(None, status='in_progress')])), 1)

    def test_missing(self):
        other = workflow('success', path='.github/workflows/clang-diff-format.yml')
        for workflows in ([], [other]):
            self.assertEqual(self.problems([check('ClangFormat', 'success')], workflows),
                             [github_merge.CI_WORKFLOW + ': did not run'])

    def test_only_the_newest_run_counts(self):
        old, new = check('title', 'failure', 1), check('title', 'success', 2)
        self.assertEqual(self.problems([old, new]), [])
        self.assertEqual(self.problems([new, old]), [])
        self.assertEqual(self.problems([check('title', 'success', 1), check('title', 'failure', 2)]), ['title: failure'])
        # The same name from another app is another check
        self.assertEqual(self.problems([old, check('title', 'success', 2, app='other')]), ['title: failure'])
        self.assertEqual(self.problems(workflows=[workflow('cancelled', 1), workflow('success', 2)]), [])


if __name__ == '__main__':
    unittest.main()
