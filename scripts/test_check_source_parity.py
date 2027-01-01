#!/usr/bin/env python3
"""Behavioural tests for scripts/check-source-parity.py (Phase 6).

Each test builds a synthetic module tree (CMakeLists.txt + .vcxproj +
.xcodeproj/project.pbxproj + the source files themselves) in a temp
directory and runs the checker as a subprocess, asserting on its exit
code and report. The expected drift is known by construction -- the
fixture lists are written by hand here, not derived from the checker.

Run:  python3 scripts/test_check_source_parity.py
"""

import json
import os
import subprocess
import sys
import tempfile
import unittest

SCRIPT = os.path.join(os.path.dirname(os.path.abspath(__file__)),
                      "check-source-parity.py")

VCXPROJ = """<?xml version="1.0" encoding="utf-8"?>
<Project xmlns="http://schemas.microsoft.com/developer/msbuild/2003">
  <ItemGroup>
    <ClCompile Include="shared.cpp" />
    <ClCompile Include="win\\OnlyWin.cpp" />
    <ClCompile Include="$(ContribPath)\\external.cpp" />
    <ClInclude Include="shared.h" />
  </ItemGroup>
</Project>
"""

PBXPROJ = """// !$*UTF8*$!
{
\tobjects = {
/* Begin PBXBuildFile section */
/* End PBXBuildFile section */
/* Begin PBXFileReference section */
\t\tAAAAAAAAAAAAAAAAAAAAAAAA /* shared.cpp */ = {isa = PBXFileReference; path = shared.cpp; sourceTree = "<group>"; };
\t\tBBBBBBBBBBBBBBBBBBBBBBBB /* shared.h */ = {isa = PBXFileReference; path = shared.h; sourceTree = "<group>"; };
\t\tCCCCCCCCCCCCCCCCCCCCCCCC /* OnlyMac.mm */ = {isa = PBXFileReference; path = OnlyMac.mm; sourceTree = "<group>"; };
\t\tDDDDDDDDDDDDDDDDDDDDDDDD /* libMod.a */ = {isa = PBXFileReference; path = libMod.a; sourceTree = BUILT_PRODUCTS_DIR; };
\t\tEEEEEEEEEEEEEEEEEEEEEEEE /* nested.cpp */ = {isa = PBXFileReference; path = nested.cpp; sourceTree = "<group>"; };
/* End PBXFileReference section */
/* Begin PBXGroup section */
\t\tFFFFFFFFFFFFFFFFFFFFFFFF /* Mod */ = {
\t\t\tisa = PBXGroup;
\t\t\tchildren = (
\t\t\t\tAAAAAAAAAAAAAAAAAAAAAAAA /* shared.cpp */,
\t\t\t\tBBBBBBBBBBBBBBBBBBBBBBBB /* shared.h */,
\t\t\t\tCCCCCCCCCCCCCCCCCCCCCCCC /* OnlyMac.mm */,
\t\t\t\tDDDDDDDDDDDDDDDDDDDDDDDD /* libMod.a */,
\t\t\t\t111111111111111111111111 /* sub */,
\t\t\t);
\t\t\tname = Mod;
\t\t\tsourceTree = "<group>";
\t\t};
\t\t111111111111111111111111 /* sub */ = {
\t\t\tisa = PBXGroup;
\t\t\tchildren = (
\t\t\t\tEEEEEEEEEEEEEEEEEEEEEEEE /* nested.cpp */,
\t\t\t);
\t\t\tpath = sub;
\t\t\tsourceTree = "<group>";
\t\t};
/* End PBXGroup section */
/* Begin PBXProject section */
\t\t222222222222222222222222 /* Project object */ = {
\t\t\tisa = PBXProject;
\t\t\tmainGroup = FFFFFFFFFFFFFFFFFFFFFFFF /* Mod */;
\t\t};
/* End PBXProject section */
\t};
}
"""

CMAKE = """list(APPEND SOURCES shared.cpp)
list(APPEND SOURCES sub/nested.cpp)
list(APPEND HEADERS shared.h)
list(APPEND SOURCES linux/OnlyLinux.cpp)
list(APPEND SOURCES ${libwww_ROOT}/HTList.c)
file(GLOB EXTRA_SOURCES "extra/*.cpp")
"""


def write(path, text=""):
    os.makedirs(os.path.dirname(path), exist_ok=True)
    with open(path, "w", encoding="utf-8") as fh:
        fh.write(text)


class ParityTest(unittest.TestCase):
    def setUp(self):
        self.tmp = tempfile.TemporaryDirectory()
        self.root = self.tmp.name
        mod = os.path.join(self.root, "Mod")
        write(os.path.join(mod, "CMakeLists.txt"), CMAKE)
        write(os.path.join(mod, "Mod.vcxproj"), VCXPROJ)
        write(os.path.join(mod, "Mod.xcodeproj", "project.pbxproj"),
              PBXPROJ)
        for rel in ("shared.cpp", "shared.h", "sub/nested.cpp",
                    "linux/OnlyLinux.cpp", "win/OnlyWin.cpp",
                    "OnlyMac.mm"):
            write(os.path.join(mod, rel), "// fixture\n")

    def tearDown(self):
        self.tmp.cleanup()

    def run_checker(self, *extra):
        proc = subprocess.run(
            [sys.executable, SCRIPT, "--root", self.root] + list(extra),
            capture_output=True, text=True)
        return proc.returncode, proc.stdout + proc.stderr

    def test_report_counts_each_list_and_bucket(self):
        code, out = self.run_checker()
        self.assertEqual(code, 0, out)
        # cmake: shared.cpp, sub/nested.cpp, shared.h, linux/OnlyLinux
        # vcxproj: shared.cpp, win/OnlyWin.cpp, shared.h
        # xcodeproj: shared.cpp, shared.h, OnlyMac.mm, sub/nested.cpp
        self.assertIn("Mod: cmake=4, vcxproj=3, xcodeproj=4", out)
        self.assertIn("cmake unresolved=1", out)   # ${libwww_ROOT}/...
        self.assertIn("cmake globbed=1", out)      # file(GLOB ...)
        self.assertIn("vcxproj unresolved=1", out)  # $(ContribPath)\...
        self.assertIn("only-in-cmake: 1", out)
        self.assertIn("Mod/linux/OnlyLinux.cpp", out)
        self.assertIn("only-in-vcxproj: 1", out)
        self.assertIn("Mod/win/OnlyWin.cpp", out)
        self.assertIn("only-in-xcodeproj: 1", out)
        self.assertIn("Mod/OnlyMac.mm", out)
        self.assertNotIn("missing-on-disk", out)

    def test_group_path_prefixes_xcode_paths(self):
        # sub/nested.cpp is only reachable through the PBXGroup whose
        # path=sub; if group prefixes were dropped it would show up as
        # Mod/nested.cpp missing-on-disk and only-in-xcodeproj.
        code, out = self.run_checker()
        self.assertEqual(code, 0, out)
        self.assertNotIn("Mod/nested.cpp", out)

    def test_missing_on_disk_and_strict(self):
        os.remove(os.path.join(self.root, "Mod", "shared.cpp"))
        code, out = self.run_checker()
        self.assertEqual(code, 0, out)  # report-only without flags
        self.assertIn("missing-on-disk: 1", out)
        self.assertIn("Mod/shared.cpp", out)
        code, out = self.run_checker("--strict")
        self.assertEqual(code, 1, out)

    def test_baseline_ratchet(self):
        baseline = os.path.join(self.root, "baseline.json")
        code, out = self.run_checker("--write-baseline", baseline)
        self.assertEqual(code, 0, out)
        with open(baseline, encoding="utf-8") as fh:
            counts = json.load(fh)
        self.assertEqual(counts["Mod"]["only-in-cmake"], 1)
        # Same tree: within baseline.
        code, out = self.run_checker("--baseline", baseline)
        self.assertEqual(code, 0, out)
        self.assertIn("drift within baseline", out)
        # Grow drift by one CMake-only file: ratchet must fail.
        with open(os.path.join(self.root, "Mod", "CMakeLists.txt"),
                  "a", encoding="utf-8") as fh:
            fh.write("list(APPEND SOURCES linux/Another.cpp)\n")
        write(os.path.join(self.root, "Mod", "linux", "Another.cpp"))
        code, out = self.run_checker("--baseline", baseline)
        self.assertEqual(code, 1, out)
        self.assertIn("DRIFT GREW", out)
        self.assertIn("only-in-cmake=2 > baseline 1", out)

    def test_unparseable_project_is_usage_error_not_empty(self):
        write(os.path.join(self.root, "Mod", "Mod.vcxproj"),
              "this is not xml")
        code, out = self.run_checker()
        self.assertEqual(code, 2, out)
        self.assertIn("XML parse error", out)

    def test_module_filter_and_bad_module(self):
        code, out = self.run_checker("--module", "Mod")
        self.assertEqual(code, 0, out)
        self.assertIn("1 module(s)", out)
        code, out = self.run_checker("--module", "NoSuchModule")
        self.assertEqual(code, 2, out)


if __name__ == "__main__":
    unittest.main(verbosity=2)
