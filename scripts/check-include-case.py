#!/usr/bin/env python3
"""Fail loudly on #include paths whose case does not match the file on disk.

Phase 7 (case-sensitivity) of the R2K16 Linux port. Windows/macOS filesystems
forgave includes such as ``"V8DataModel/DataModel.h"`` for a file that really
lives at ``App/include/v8datamodel/DataModel.h``; a case-sensitive Linux
filesystem does not, and the compiler error points at the include, not at the
case mismatch. This checker makes that class of error explicit, in CI and
locally, before a build does.

How it works
------------
* Index every file under --root by its lower-cased, slash-separated path.
* Scan first-party C/C++/ObjC sources for ``#include "..."`` / ``#include <...>``.
* An include is OK when some indexed file ends with the include path in exact
  case (include search paths make suffix matching the right model here: the
  tree has many ``include/`` roots and no single one is authoritative).
* An include is a case error when files match it case-insensitively but none
  matches exactly. The correction is the on-disk tail of the match.
* Backslash separators are always an error (they are not path separators on
  Linux), corrected to ``/`` plus any case fix.
* A leading ``./`` / ``../`` prefix (or ``/``) is part of how the include
  resolves, not of the tail being case-checked: corrections keep it, so
  ``"../Util/Http.h"`` fixes to ``"../util/Http.h"``, never to a bare
  ``"util/Http.h"`` that would resolve through a different search path.
* Includes with no match at all (system headers, Boost, generated files) are
  ignored: absence from this tree is not evidence of a case error.
* If case-insensitive matches disagree on the corrected spelling, the include
  is reported as ambiguous and never auto-fixed.

Exit codes: 0 = clean, 1 = case/backslash/ambiguous errors found (or, with
--fix, errors that could not be fixed), 2 = usage error.

Usage:
    python3 scripts/check-include-case.py [--root DIR] [--fix]
                                          [--exclude DIR]...
                                          [--no-default-excludes]

Vendored trees are excluded from *scanning* by default (their includes are
upstream's problem) but still indexed as targets, so a first-party include
into a vendored tree is still case-checked.
"""

import argparse
import os
import re
import sys

SOURCE_EXTS = {".h", ".hh", ".hpp", ".hxx", ".inl",
               ".c", ".cc", ".cpp", ".cxx", ".m", ".mm"}

# Vendored / generated trees: not scanned as includers by default.
DEFAULT_EXCLUDES = [
    ".git",
    "Library",
    "App/Lua-5.1.4",
    "App.BulletPhysics",
    "Network/raknet",
    "boostlibs",
    "fmod",
    "QTitanRibbon",
    "ClientShared/rapidjson",
]

INCLUDE_RE = re.compile(
    r'^(?P<indent>[ \t]*#[ \t]*include[ \t]*)(?P<open>["<])'
    r'(?P<path>[^">]+)(?P<close>[">])'
)


def posix(relpath):
    return relpath.replace(os.sep, "/")


def build_index(root):
    """Map lower-cased basename -> list of real paths, for every file.

    Keying by basename keeps corrections_for() proportional to how many
    files share the included name instead of scanning every path in the
    tree for every distinct include, which matters on a tree this size
    when the checker runs repo-wide in CI.
    """
    index = {}
    all_files = []
    for dirpath, dirnames, filenames in os.walk(root):
        if ".git" in dirnames:
            dirnames.remove(".git")
        for name in filenames:
            rel = posix(os.path.relpath(os.path.join(dirpath, name), root))
            all_files.append(rel)
            index.setdefault(name.lower(), []).append(rel)
    return index, all_files


def split_prefix(normalized):
    """Split an include into (resolution prefix, tail parts).

    The prefix is any leading ``/``, ``./`` and ``../`` segments, kept
    verbatim (with ``/`` separators) so a correction can reattach it.
    """
    prefix = ""
    rest = normalized
    if rest.startswith("/"):
        prefix, rest = "/", rest.lstrip("/")
    while rest.startswith("./") or rest.startswith("../"):
        seg, _, rest = rest.partition("/")
        prefix += seg + "/"
    parts = [p for p in rest.split("/") if p not in ("", ".")]
    return prefix, parts


def corrections_for(include, index):
    """Return (status, corrected) for one include path.

    status: "ok" | "case" | "ambiguous" | "unknown"
    corrected: the on-disk spelling of the include tail, when unambiguous.
    """
    normalized = include.replace("\\", "/")
    # Suffix matching handles the tail; the prefix is resolution, kept
    # aside and reattached to any correction.
    prefix, parts = split_prefix(normalized)
    if not parts:
        return "unknown", None
    tail = "/".join(parts)
    tail_lower = tail.lower()

    exact = False
    corrected_spellings = set()
    # Any indexed file whose path ends with /<tail> (or equals it) matches.
    # The index is keyed by lower-cased basename, so only files sharing
    # the included name are probed.
    for real in index.get(parts[-1].lower(), []):
        if real.lower() == tail_lower or \
                real.lower().endswith("/" + tail_lower):
            real_tail = "/".join(real.split("/")[-len(parts):])
            if real_tail == tail:
                exact = True
            else:
                corrected_spellings.add(real_tail)
    if exact:
        return "ok", prefix + tail
    if not corrected_spellings:
        return "unknown", None
    if len(corrected_spellings) == 1:
        return "case", prefix + corrected_spellings.pop()
    return "ambiguous", None


def is_excluded(rel, excludes):
    return any(rel == ex or rel.startswith(ex + "/") for ex in excludes)


def scan(root, excludes, fix):
    index, all_files = build_index(root)
    cache = {}
    problems = []   # (file, line, include, status, corrected)
    fixed = 0
    scanned = 0

    for rel in sorted(all_files):
        if os.path.splitext(rel)[1].lower() not in SOURCE_EXTS:
            continue
        if is_excluded(rel, excludes):
            continue
        scanned += 1
        full = os.path.join(root, rel)
        with open(full, "r", encoding="utf-8", errors="surrogateescape",
                  newline="") as fh:
            lines = fh.readlines()

        changed = False
        in_block_comment = False
        for lineno, line in enumerate(lines, 1):
            stripped = line.strip()
            if in_block_comment:
                if "*/" in stripped:
                    in_block_comment = False
                continue
            if stripped.startswith("/*") and "*/" not in stripped[2:]:
                in_block_comment = True
                continue
            if stripped.startswith("//"):
                continue
            m = INCLUDE_RE.match(line)
            if not m:
                continue
            include = m.group("path")
            has_backslash = "\\" in include
            if include not in cache:
                cache[include] = corrections_for(include, index)
            status, corrected = cache[include]

            if status == "ok" and not has_backslash:
                continue
            if status == "unknown" and not has_backslash:
                continue
            if status == "unknown" and has_backslash:
                # Still wrong on Linux even if the target is external.
                status, corrected = "backslash", include.replace("\\", "/")
            elif status == "ok" and has_backslash:
                status, corrected = "backslash", include.replace("\\", "/")

            problems.append((rel, lineno, include, status, corrected))
            if fix and corrected is not None:
                lines[lineno - 1] = (
                    m.group("indent") + m.group("open") + corrected
                    + m.group("close") + line[m.end():]
                )
                changed = True
                fixed += 1

        if changed:
            with open(full, "w", encoding="utf-8",
                      errors="surrogateescape", newline="") as fh:
                fh.writelines(lines)

    return scanned, problems, fixed


def main(argv=None):
    parser = argparse.ArgumentParser(
        description="Check #include paths against on-disk case.")
    parser.add_argument("--root", default=None,
                        help="repository root (default: parent of scripts/)")
    parser.add_argument("--fix", action="store_true",
                        help="rewrite unambiguous case/backslash errors in place")
    parser.add_argument("--exclude", action="append", default=[],
                        metavar="DIR",
                        help="extra tree-relative dir to not scan (repeatable)")
    parser.add_argument("--no-default-excludes", action="store_true",
                        help="also scan vendored trees")
    args = parser.parse_args(argv)

    root = args.root
    if root is None:
        root = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
    if not os.path.isdir(root):
        print("error: --root %r is not a directory" % root, file=sys.stderr)
        return 2

    excludes = list(args.exclude)
    if not args.no_default_excludes:
        excludes = DEFAULT_EXCLUDES + excludes
    excludes = [posix(e).strip("/") for e in excludes]

    scanned, problems, fixed = scan(root, excludes, args.fix)

    unfixed = 0
    for rel, lineno, include, status, corrected in problems:
        if corrected is not None:
            verb = "fixed" if args.fix else "should be"
            print('%s:%d: #include "%s" %s "%s" [%s]'
                  % (rel, lineno, include, verb, corrected, status))
            if not args.fix:
                unfixed += 1
        else:
            print('%s:%d: #include "%s" is AMBIGUOUS: multiple on-disk '
                  'spellings differ only by case; fix by hand'
                  % (rel, lineno, include))
            unfixed += 1

    print("check-include-case: scanned %d files, %d problem(s)%s"
          % (scanned, len(problems),
             ", %d fixed" % fixed if args.fix else ""))
    if unfixed:
        print("check-include-case: FAIL (%d unfixed)" % unfixed,
              file=sys.stderr)
        return 1
    return 0


if __name__ == "__main__":
    sys.exit(main())
