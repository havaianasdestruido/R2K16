#!/usr/bin/env python3
"""Behaviour tests for bootstrap-linux.sh / build-studio.sh.

Phase 19 (dependency lockfile) in service of Phase 71 (Studio builds):
the scripts are the entry point a fresh machine/CI uses, so their
observable contract is tested by running them, not by grepping them.

Oracle: PHASES.md priorities + the CMake option names declared in the
root CMakeLists.txt / RobloxStudio/CMakeLists.txt at the time of
writing (RBX_BUILD_STUDIO, RBX_STUDIO_QT_MAJOR=4|6,
RBX_STUDIO_RIBBON=native|qtitan, target RobloxStudio, Qt6 >= 6.2
components Core/Gui/Widgets/Network/Xml/PrintSupport/Concurrent).
A wrong behaviour these reject: bootstrap that installs no Qt6 (Studio
configure then dies in find_package(Qt6)), a build script that never
turns Studio on, or a --check that reports missing tools but exits 0.

Run: python3 scripts/test_bootstrap_studio.py
"""

import os
import shutil
import subprocess
import sys
import tempfile
import unittest

SCRIPTS = os.path.dirname(os.path.abspath(__file__))
BOOTSTRAP = os.path.join(SCRIPTS, "bootstrap-linux.sh")
BUILD_STUDIO = os.path.join(SCRIPTS, "build-studio.sh")

# The Qt6 base development package per manager: every Qt6 component
# RobloxStudio/CMakeLists.txt asks for ships in it. apt is the known
# Ubuntu 24.04 name; the others are the usual equivalents.
QT6_PACKAGE = {
    "apt": "qt6-base-dev",
    "dnf": "qt6-qtbase-devel",
    "pacman": "qt6-base",
    "zypper": "qt6-base-devel",
}
# Core packages the CMake modules already required before Qt6; the
# lockfile must not lose them while gaining Studio's.
CORE_PACKAGE = {
    "apt": "libsndfile1-dev",
    "dnf": "libsndfile-devel",
    "pacman": "libsndfile",
    "zypper": "libsndfile-devel",
}
# Phase 13 graphics dependencies: GraphicsDeps.cmake fails configure
# without libpng/FreeType/Fontconfig, so every manager's lockfile
# must keep installing all three (apt names are the known Ubuntu
# 24.04 ones; the others are the usual equivalents).
GRAPHICS_PACKAGES = {
    "apt": ("libpng-dev", "libfreetype-dev", "libfontconfig1-dev"),
    "dnf": ("libpng-devel", "freetype-devel", "fontconfig-devel"),
    "pacman": ("libpng", "freetype2", "fontconfig"),
    "zypper": ("libpng16-devel", "freetype2-devel", "fontconfig-devel"),
}


def run(args, **kw):
    return subprocess.run(args, capture_output=True, text=True, **kw)


@unittest.skipUnless(sys.platform.startswith("linux"), "Linux scripts")
class BootstrapPackagesTest(unittest.TestCase):
    def packages(self, manager):
        r = run(["bash", BOOTSTRAP, "--print-packages", manager])
        self.assertEqual(r.returncode, 0, r.stderr)
        lines = [ln.strip() for ln in r.stdout.splitlines() if ln.strip()]
        # Machine-readable: one package per line, no prose, no dupes.
        self.assertEqual(len(lines), len(set(lines)), lines)
        for ln in lines:
            self.assertNotIn(" ", ln)
        return lines

    def test_every_manager_installs_qt6_and_keeps_core(self):
        for manager in QT6_PACKAGE:
            with self.subTest(manager=manager):
                pkgs = self.packages(manager)
                self.assertIn(QT6_PACKAGE[manager], pkgs)
                self.assertIn(CORE_PACKAGE[manager], pkgs)

    def test_every_manager_installs_phase13_graphics_deps(self):
        for manager, expected in GRAPHICS_PACKAGES.items():
            with self.subTest(manager=manager):
                pkgs = self.packages(manager)
                for pkg in expected:
                    self.assertIn(pkg, pkgs)

    def test_no_qtwebengine(self):
        # Phase 70 decision: web views go to the system browser.
        for manager in QT6_PACKAGE:
            for pkg in self.packages(manager):
                self.assertNotIn("webengine", pkg.lower())

    def test_unknown_manager_is_usage_error(self):
        r = run(["bash", BOOTSTRAP, "--print-packages", "bogus"])
        self.assertEqual(r.returncode, 2)
        self.assertIn("bogus", r.stderr)

    def test_unknown_argument_is_usage_error(self):
        r = run(["bash", BOOTSTRAP, "--bogus"])
        self.assertEqual(r.returncode, 2)

    def test_check_exit_code_matches_report(self):
        r = run(["bash", BOOTSTRAP, "--check"])
        if "MISSING" in r.stdout:
            self.assertEqual(r.returncode, 1, r.stdout)
        else:
            self.assertEqual(r.returncode, 0, r.stdout)
        # Qt6 is always probed, present or not: Studio needs it.
        self.assertIn("Qt6 CMake config", r.stdout)
        # Phase 13 graphics deps are always probed too: configure
        # fails without them, so --check must never call a machine
        # "all present" while one is missing. Each line is either
        # "ok      pkg-config <name> <version>" or
        # "MISSING pkg-config <name>".
        for pc in ("libpng", "freetype2", "fontconfig"):
            self.assertIn("pkg-config " + pc, r.stdout)


@unittest.skipUnless(sys.platform.startswith("linux"), "Linux scripts")
class BuildStudioDryRunTest(unittest.TestCase):
    def dry_run(self, *extra):
        # Copy into a scratch tree so ROOT resolves like a checkout's
        # scripts/.. without touching the real tree.
        with tempfile.TemporaryDirectory() as td:
            os.makedirs(os.path.join(td, "scripts"))
            dst = os.path.join(td, "scripts", "build-studio.sh")
            shutil.copy(BUILD_STUDIO, dst)
            r = run(["bash", dst, "--dry-run", *extra])
            self.assertEqual(r.returncode, 0, r.stderr)
            self.assertFalse(os.path.exists(os.path.join(td, "build")),
                             "--dry-run must not create the build dir")
            return r.stdout

    def test_linux_configure_turns_studio_qt6_native_on(self):
        out = self.dry_run()
        for flag in ("-DRBX_BUILD_STUDIO=ON", "-DRBX_STUDIO_QT_MAJOR=6",
                     "-DRBX_STUDIO_RIBBON=native",
                     "--target RobloxStudio"):
            self.assertIn(flag, out)

    def test_extra_args_come_after_defaults_so_they_win(self):
        out = self.dry_run("-DRBX_STUDIO_RIBBON=qtitan")
        self.assertLess(out.index("-DRBX_STUDIO_RIBBON=native"),
                        out.rindex("-DRBX_STUDIO_RIBBON=qtitan"))


if __name__ == "__main__":
    unittest.main(verbosity=2)
