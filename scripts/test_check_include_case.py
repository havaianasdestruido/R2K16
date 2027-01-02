#!/usr/bin/env python3
"""Behavioural tests for scripts/check-include-case.py (Phase 7).

Each test builds a synthetic tree in a temp directory -- the on-disk
spelling is known by construction (``App/include/util/Http.h``,
``App/include/util/standardout.h``, ``Base/include/util/SafeToLower.h``,
mirroring the real tree) -- and runs the checker as a subprocess,
asserting on its exit code, its report, and, with ``--fix``, the exact
rewritten include lines. Expected corrections are written by hand here,
not derived from the checker.

Run:  python3 scripts/test_check_include_case.py
"""

import os
import subprocess
import sys
import tempfile
import unittest

SCRIPT = os.path.join(os.path.dirname(os.path.abspath(__file__)),
                      "check-include-case.py")


def write(root, rel, text="#pragma once\n"):
    path = os.path.join(root, rel)
    os.makedirs(os.path.dirname(path), exist_ok=True)
    with open(path, "w", encoding="utf-8", newline="") as fh:
        fh.write(text)
    return path


class CheckIncludeCaseTest(unittest.TestCase):
    def setUp(self):
        self.tmp = tempfile.TemporaryDirectory()
        self.root = self.tmp.name
        # On-disk spelling, as in the real tree: lowercase util dirs.
        write(self.root, "App/include/util/Http.h")
        write(self.root, "App/include/util/standardout.h")
        write(self.root, "App/include/util/ProgramMemoryChecker.h")
        write(self.root, "Base/include/util/SafeToLower.h")

    def tearDown(self):
        self.tmp.cleanup()

    def run_checker(self, *extra):
        return subprocess.run(
            [sys.executable, SCRIPT, "--root", self.root, *extra],
            capture_output=True, text=True)

    def test_util_case_is_reported_and_fixed(self):
        src = write(self.root, "Network/Client.cpp",
                    '#include "Util/ProgramMemoryChecker.h"\n'
                    '#include "util/standardout.h"\n')
        result = self.run_checker()
        self.assertEqual(result.returncode, 1)
        self.assertIn('"Util/ProgramMemoryChecker.h" should be '
                      '"util/ProgramMemoryChecker.h"', result.stdout)
        self.assertNotIn("standardout", result.stdout)

        result = self.run_checker("--fix")
        self.assertEqual(result.returncode, 0, result.stdout + result.stderr)
        with open(src) as fh:
            self.assertEqual(fh.read(),
                             '#include "util/ProgramMemoryChecker.h"\n'
                             '#include "util/standardout.h"\n')
        # Clean after the fix: a second run finds nothing.
        self.assertEqual(self.run_checker().returncode, 0)

    def test_filename_case_inside_util(self):
        # Directory right, file name wrong in both directions.
        write(self.root, "App/util/MD5Hasher.cpp",
              '#include "Util/StandardOut.h"\n'
              '#include "util/http.h"\n')
        result = self.run_checker()
        self.assertEqual(result.returncode, 1)
        self.assertIn('"Util/StandardOut.h" should be '
                      '"util/standardout.h"', result.stdout)
        self.assertIn('"util/http.h" should be "util/Http.h"',
                      result.stdout)

    def test_relative_prefix_is_preserved_by_fix(self):
        # Regression: --fix used to strip ../ and ./, rewriting a
        # relative include into a search-path include.
        src = write(self.root, "App/util/sub/A.cpp",
                    '#include "../Util/Http.h"\n'
                    '#include "./Util/Http.h"\n'
                    '#include "..\\Util\\Http.h"\n')
        result = self.run_checker("--fix")
        self.assertEqual(result.returncode, 0, result.stdout + result.stderr)
        with open(src) as fh:
            self.assertEqual(fh.read(),
                             '#include "../util/Http.h"\n'
                             '#include "./util/Http.h"\n'
                             '#include "../util/Http.h"\n')

    def test_backslash_and_angle_brackets(self):
        src = write(self.root, "App/util/WinInet.cpp",
                    '#include "Util\\SafeToLower.h"\n'
                    '#include <Util/Http.h>\n')
        result = self.run_checker("--fix")
        self.assertEqual(result.returncode, 0, result.stdout + result.stderr)
        with open(src) as fh:
            self.assertEqual(fh.read(),
                             '#include "util/SafeToLower.h"\n'
                             '#include <util/Http.h>\n')

    def test_unknown_includes_are_ignored(self):
        # System/Boost/generated headers absent from the tree are not
        # evidence of a case error.
        write(self.root, "App/util/A.cpp",
              '#include <windows.h>\n'
              '#include "boost/thread/mutex.hpp"\n'
              '#include "security/RandomConstant.h"\n')
        result = self.run_checker()
        self.assertEqual(result.returncode, 0, result.stdout)
        self.assertIn("0 problem(s)", result.stdout)

    def test_comments_are_not_scanned(self):
        write(self.root, "App/util/A.cpp",
              '// #include "Util/Http.h"\n'
              '/*\n#include "Util/Http.h"\n*/\n'
              '#include "util/Http.h" // trailing comment stays\n')
        result = self.run_checker()
        self.assertEqual(result.returncode, 0, result.stdout)

    def test_ambiguous_spelling_is_never_auto_fixed(self):
        # Two on-disk spellings differing only by case: the checker must
        # report ambiguity and leave the file alone even with --fix.
        write(self.root, "Other/include/Util/Http.h")
        src = write(self.root, "App/util/A.cpp",
                    '#include "UTIL/Http.h"\n')
        result = self.run_checker("--fix")
        self.assertEqual(result.returncode, 1)
        self.assertIn("AMBIGUOUS", result.stdout)
        with open(src) as fh:
            self.assertEqual(fh.read(), '#include "UTIL/Http.h"\n')

    def test_vendored_tree_not_scanned_but_indexed(self):
        # Default excludes: vendored sources are not scanned as
        # includers, but a first-party include into them is checked.
        write(self.root, "Library/vendor/Thing.h")
        write(self.root, "Library/vendor/V.cpp",
              '#include "Util/Http.h"\n')
        write(self.root, "App/util/A.cpp",
              '#include "Vendor/Thing.h"\n')
        result = self.run_checker()
        self.assertEqual(result.returncode, 1)
        self.assertIn('"Vendor/Thing.h" should be "vendor/Thing.h"',
                      result.stdout)
        self.assertNotIn("V.cpp", result.stdout)


if __name__ == "__main__":
    unittest.main()
