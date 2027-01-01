#!/usr/bin/env python3
"""Report source-list drift between CMake, .vcxproj and .xcodeproj lists.

Phase 6 (source-list parity) of the R2K16 Linux port. The tree carries
three parallel build definitions -- CMake (Linux/Android/UNIX), MSBuild
``.vcxproj`` (Windows/Xbox) and Xcode ``project.pbxproj`` (macOS/iOS) --
and nothing compared them, so a file added to one list silently never
reached the other builds. Proven examples from ``docs/linux-audit.md``:
``ClientShared/SDLGameController.cpp`` existed on disk but in no CMake
list (4.3), and ``Rendering/GfxCore/CMakeLists.txt`` named GL context
files that do not exist (6.5). Studio and the shared core (the heart of
the port, PHASES.md priorities) cannot build on Linux until the CMake
lists are reconciled with the lists Windows/macOS actually compile, and
reconciliation needs a measurement first. This script is that
measurement; it changes nothing.

How it works
------------
* A *module* is a directory holding ``CMakeLists.txt`` plus at least one
  ``*.vcxproj`` or ``*.xcodeproj/project.pbxproj``. Vendored trees are
  skipped by default (same list as ``scripts/check-include-case.py``);
  ``--module DIR`` restricts the run to named modules.
* CMake list: source-looking tokens (known source/header extensions)
  inside ``list(APPEND ...)``, ``set(...)``, ``add_library(...)``,
  ``add_executable(...)`` and ``target_sources(...)`` commands.
  ``${CMAKE_CURRENT_SOURCE_DIR}/x`` is resolved; any other ``${...}``
  token is counted as *unresolved* and never guessed. ``file(GLOB ...)``
  and ``include_project_files(...)`` are reported as *globbed*: the
  files they pull in are real but not enumerable from the list text.
* ``.vcxproj`` list: ``ClCompile``/``ClInclude`` ``Include`` attributes,
  backslashes normalised, resolved against the project directory.
  MSBuild macros (``$(...)``) are counted unresolved. An item excluded
  from some configuration still counts as listed: this compares lists,
  not per-configuration build inputs.
* ``project.pbxproj`` list: ``PBXFileReference`` entries with a source
  extension, resolved through the ``PBXGroup`` hierarchy (a group's
  ``path`` prefixes its children; its ``name`` does not). References
  into ``BUILT_PRODUCTS_DIR``/SDK trees are skipped, not drift.
* Every path is normalised to a repo-relative POSIX path, so
  ``..\\ClientShared\\X.cpp`` from ``Base/`` and
  ``../ClientShared/X.cpp`` from ``Base/CMakeLists.txt`` compare equal.
* Drift categories per module: ``only-in-cmake``, ``only-in-vcxproj``,
  ``only-in-xcodeproj`` (listed in exactly that one of the lists the
  module has) and ``missing-on-disk`` (listed somewhere, absent from
  the tree -- only meaningful on a full checkout). Platform-only files
  (``Win/``, ``Darwin/``, ``Linux/``) legitimately land in the
  only-in-* buckets today; the point is that the buckets are counted,
  reviewed, and only ever shrink.

Ratchet (the Phase 6 gate: "drift list shrinking, never growing")
------------------------------------------------------------------
``--write-baseline FILE`` records the per-module, per-category counts
as JSON. ``--baseline FILE`` fails (exit 1) when any count grows past
the baseline or a module/category appears that the baseline does not
know. ``--strict`` fails on any drift at all. With neither flag the
script only reports and exits 0, so it can run before a baseline is
agreed. Exit 2 is a usage/parse error: a project file this script
cannot parse is reported loudly, never silently treated as empty.

Usage:
    python3 scripts/check-source-parity.py [--root DIR]
        [--module DIR]... [--exclude DIR]... [--no-default-excludes]
        [--baseline FILE | --write-baseline FILE] [--strict]
        [--max-list N]
"""

import argparse
import json
import os
import re
import sys
import xml.etree.ElementTree as ET

SOURCE_EXTS = {".h", ".hh", ".hpp", ".hxx", ".inl",
               ".c", ".cc", ".cpp", ".cxx", ".m", ".mm"}

# Vendored / generated trees: not modules by default (mirrors
# scripts/check-include-case.py so both Phase 6/7 checks agree).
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

CATEGORIES = ("only-in-cmake", "only-in-vcxproj",
              "only-in-xcodeproj", "missing-on-disk")


def posix(relpath):
    return relpath.replace(os.sep, "/")


def is_excluded(rel, excludes):
    return any(rel == ex or rel.startswith(ex + "/") for ex in excludes)


def normalize(root, base_dir, raw):
    """Repo-relative POSIX path for `raw` written relative to base_dir.

    Returns None for paths that escape the root or carry a macro this
    script refuses to guess at.
    """
    raw = raw.strip().strip('"').replace("\\", "/")
    if not raw or "$" in raw or raw.startswith("/"):
        return None
    joined = os.path.normpath(os.path.join(base_dir, raw))
    rel = os.path.relpath(joined, root)
    if rel.startswith(".." + os.sep) or rel == "..":
        return None
    return posix(rel)


def has_source_ext(path):
    return os.path.splitext(path)[1].lower() in SOURCE_EXTS


# ---------------------------------------------------------------- CMake

CMAKE_COMMAND_RE = re.compile(
    r"\b(list\s*\(\s*APPEND|set\s*\(|add_library\s*\(|"
    r"add_executable\s*\(|target_sources\s*\()")
CMAKE_GLOB_RE = re.compile(r"\b(file\s*\(\s*GLOB|include_project_files)\b")
CMAKE_TOKEN_RE = re.compile(r'"([^"]*)"|([^\s()#]+)')


def _cmake_commands(text):
    """Yield (command, body) for each list-bearing CMake command.

    Parentheses are balanced; quoted strings and # comments are
    honoured so a paren inside either cannot end a command early.
    """
    pos = 0
    while True:
        m = CMAKE_COMMAND_RE.search(text, pos)
        if not m:
            return
        depth = 1
        i = m.end()
        in_quote = False
        while i < len(text) and depth:
            ch = text[i]
            if in_quote:
                if ch == '"':
                    in_quote = False
            elif ch == '"':
                in_quote = True
            elif ch == "#":
                nl = text.find("\n", i)
                i = len(text) if nl == -1 else nl
                continue
            elif ch == "(":
                depth += 1
            elif ch == ")":
                depth -= 1
            i += 1
        yield m.group(1), text[m.end():i - 1]
        pos = i


def parse_cmake(root, module_dir):
    """(listed paths, unresolved count, globbed count) for a module."""
    path = os.path.join(module_dir, "CMakeLists.txt")
    with open(path, "r", encoding="utf-8", errors="surrogateescape") as fh:
        text = fh.read()
    listed = set()
    unresolved = 0
    globbed = len(CMAKE_GLOB_RE.findall(text))
    for _command, body in _cmake_commands(text):
        # Drop comments outside quotes, then tokenise.
        body = re.sub(r"#[^\n]*", "", body)
        for quoted, bare in CMAKE_TOKEN_RE.findall(body):
            token = quoted or bare
            token = token.replace("${CMAKE_CURRENT_SOURCE_DIR}/", "")
            token = token.replace("${CMAKE_CURRENT_LIST_DIR}/", "")
            if not has_source_ext(token):
                continue
            rel = normalize(root, module_dir, token)
            if rel is None:
                unresolved += 1
            else:
                listed.add(rel)
    return listed, unresolved, globbed


# -------------------------------------------------------------- .vcxproj

def parse_vcxproj(root, project_path):
    """(listed paths, unresolved count) for one .vcxproj file."""
    try:
        tree = ET.parse(project_path)
    except ET.ParseError as exc:
        raise ValueError("%s: XML parse error: %s" % (project_path, exc))
    base_dir = os.path.dirname(project_path)
    listed = set()
    unresolved = 0
    for elem in tree.iter():
        tag = elem.tag.rsplit("}", 1)[-1]
        if tag not in ("ClCompile", "ClInclude"):
            continue
        include = elem.get("Include")
        if not include or not has_source_ext(include.replace("\\", "/")):
            continue
        rel = normalize(root, base_dir, include)
        if rel is None:
            unresolved += 1
        else:
            listed.add(rel)
    return listed, unresolved


# ------------------------------------------------------------- .pbxproj

# One object:  ID /* comment */ = { ... };   Bodies nest (children
# lists, attributes dicts), so objects are cut by brace balancing
# rather than a single regex.
PBX_OBJECT_RE = re.compile(r"([0-9A-Fa-f]{24})\s*(?:/\*.*?\*/)?\s*=\s*\{")
PBX_FIELD_RE = {
    "isa": re.compile(r"\bisa\s*=\s*([A-Za-z0-9_]+)\s*;"),
    "path": re.compile(r"\bpath\s*=\s*(\"(?:[^\"\\]|\\.)*\"|[^;]+?)\s*;"),
    "sourceTree": re.compile(
        r"\bsourceTree\s*=\s*(\"(?:[^\"\\]|\\.)*\"|[^;]+?)\s*;"),
    "mainGroup": re.compile(r"\bmainGroup\s*=\s*([0-9A-Fa-f]{24})"),
}
PBX_CHILDREN_RE = re.compile(r"\bchildren\s*=\s*\((.*?)\)\s*;", re.S)
PBX_ID_RE = re.compile(r"\b([0-9A-Fa-f]{24})\b")


def _pbx_objects(text):
    objects = {}
    for m in PBX_OBJECT_RE.finditer(text):
        depth = 1
        i = m.end()
        in_quote = False
        while i < len(text) and depth:
            ch = text[i]
            if in_quote:
                if ch == "\\":
                    i += 1
                elif ch == '"':
                    in_quote = False
            elif ch == '"':
                in_quote = True
            elif ch == "{":
                depth += 1
            elif ch == "}":
                depth -= 1
            i += 1
        objects[m.group(1)] = text[m.end():i - 1]
    return objects


def _pbx_field(body, name):
    m = PBX_FIELD_RE[name].search(body)
    if not m:
        return None
    value = m.group(1).strip()
    if value.startswith('"') and value.endswith('"'):
        value = value[1:-1].replace('\\"', '"').replace("\\\\", "\\")
    return value


def parse_pbxproj(root, project_path):
    """(listed paths, unresolved count) for one project.pbxproj file."""
    with open(project_path, "r", encoding="utf-8",
              errors="surrogateescape") as fh:
        text = fh.read()
    objects = _pbx_objects(text)
    if not objects:
        raise ValueError("%s: no PBX objects found" % project_path)
    # project.pbxproj lives in <Module>.xcodeproj/ inside the module.
    module_dir = os.path.dirname(os.path.dirname(project_path))

    main_group = None
    for body in objects.values():
        if _pbx_field(body, "isa") == "PBXProject":
            m = PBX_FIELD_RE["mainGroup"].search(body)
            if m:
                main_group = m.group(1)
    if main_group is None:
        raise ValueError("%s: no PBXProject mainGroup" % project_path)

    listed = set()
    unresolved = 0
    seen = set()

    def walk(obj_id, prefix):
        nonlocal unresolved
        if obj_id in seen:
            return
        seen.add(obj_id)
        body = objects.get(obj_id)
        if body is None:
            unresolved += 1
            return
        isa = _pbx_field(body, "isa")
        if isa in ("PBXGroup", "PBXVariantGroup"):
            group_path = _pbx_field(body, "path")
            child_prefix = prefix
            if group_path and _pbx_field(body, "sourceTree") in (
                    "<group>", None):
                child_prefix = os.path.join(prefix, group_path)
            m = PBX_CHILDREN_RE.search(body)
            if m:
                for child in PBX_ID_RE.findall(m.group(1)):
                    walk(child, child_prefix)
        elif isa == "PBXFileReference":
            ref_path = _pbx_field(body, "path")
            source_tree = _pbx_field(body, "sourceTree")
            if not ref_path or not has_source_ext(ref_path):
                return
            if source_tree in ("BUILT_PRODUCTS_DIR", "SDKROOT",
                               "DEVELOPER_DIR", "PLATFORM_DIR"):
                return  # product/SDK reference, not a source list entry
            if source_tree == "SOURCE_ROOT":
                base = module_dir
                raw = ref_path
            elif source_tree in ("<group>", None):
                base = module_dir
                raw = os.path.join(prefix, ref_path)
            else:
                unresolved += 1
                return
            rel = normalize(root, base, raw)
            if rel is None:
                unresolved += 1
            else:
                listed.add(rel)

    walk(main_group, "")
    return listed, unresolved


# --------------------------------------------------------------- modules

def discover_modules(root, excludes):
    modules = []
    for dirpath, dirnames, filenames in os.walk(root):
        rel = posix(os.path.relpath(dirpath, root))
        if rel == ".":
            rel = ""
        dirnames[:] = [d for d in dirnames
                       if not is_excluded(
                           (rel + "/" + d).strip("/"), excludes)]
        if "CMakeLists.txt" not in filenames:
            continue
        has_vcxproj = any(f.endswith(".vcxproj") for f in filenames)
        has_xcodeproj = any(
            d.endswith(".xcodeproj") and os.path.isfile(
                os.path.join(dirpath, d, "project.pbxproj"))
            for d in dirnames)
        if has_vcxproj or has_xcodeproj:
            modules.append(dirpath)
    return sorted(modules)


def module_report(root, module_dir):
    """Drift buckets + list sizes for one module directory."""
    rel_module = posix(os.path.relpath(module_dir, root)) or "."
    lists = {}
    notes = {}

    listed, unresolved, globbed = parse_cmake(root, module_dir)
    lists["cmake"] = listed
    notes["cmake"] = (unresolved, globbed)

    for name in sorted(os.listdir(module_dir)):
        full = os.path.join(module_dir, name)
        if name.endswith(".vcxproj"):
            listed, unresolved = parse_vcxproj(root, full)
            lists.setdefault("vcxproj", set()).update(listed)
            prev = notes.get("vcxproj", (0, 0))
            notes["vcxproj"] = (prev[0] + unresolved, 0)
        elif name.endswith(".xcodeproj"):
            pbx = os.path.join(full, "project.pbxproj")
            if os.path.isfile(pbx):
                listed, unresolved = parse_pbxproj(root, pbx)
                lists.setdefault("xcodeproj", set()).update(listed)
                prev = notes.get("xcodeproj", (0, 0))
                notes["xcodeproj"] = (prev[0] + unresolved, 0)

    buckets = {}
    for kind in ("cmake", "vcxproj", "xcodeproj"):
        if kind not in lists:
            continue
        others = set()
        for other_kind, other in lists.items():
            if other_kind != kind:
                others |= other
        buckets["only-in-" + kind] = sorted(lists[kind] - others)
    everywhere = set()
    for listed in lists.values():
        everywhere |= listed
    buckets["missing-on-disk"] = sorted(
        p for p in everywhere
        if not os.path.isfile(os.path.join(root, p)))
    return rel_module, lists, notes, buckets


def main(argv=None):
    parser = argparse.ArgumentParser(
        description="Compare CMake/.vcxproj/.xcodeproj source lists.")
    parser.add_argument("--root", default=None,
                        help="repository root (default: parent of scripts/)")
    parser.add_argument("--module", action="append", default=[],
                        metavar="DIR",
                        help="only this module dir, root-relative "
                             "(repeatable)")
    parser.add_argument("--exclude", action="append", default=[],
                        metavar="DIR",
                        help="extra tree-relative dir to skip (repeatable)")
    parser.add_argument("--no-default-excludes", action="store_true",
                        help="also scan vendored trees")
    parser.add_argument("--baseline", default=None, metavar="FILE",
                        help="fail if any drift count exceeds this "
                             "JSON baseline")
    parser.add_argument("--write-baseline", default=None, metavar="FILE",
                        help="write current drift counts as JSON baseline")
    parser.add_argument("--strict", action="store_true",
                        help="fail on any drift at all")
    parser.add_argument("--max-list", type=int, default=20, metavar="N",
                        help="max drift paths printed per bucket "
                             "(default 20, 0 = counts only)")
    args = parser.parse_args(argv)

    root = args.root
    if root is None:
        root = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
    root = os.path.abspath(root)
    if not os.path.isdir(root):
        print("error: --root %r is not a directory" % root, file=sys.stderr)
        return 2

    excludes = list(args.exclude)
    if not args.no_default_excludes:
        excludes = DEFAULT_EXCLUDES + excludes
    excludes = [posix(e).strip("/") for e in excludes]

    if args.module:
        module_dirs = [os.path.join(root, m) for m in args.module]
        for module_dir in module_dirs:
            if not os.path.isfile(os.path.join(module_dir,
                                               "CMakeLists.txt")):
                print("error: --module %r has no CMakeLists.txt"
                      % module_dir, file=sys.stderr)
                return 2
    else:
        module_dirs = discover_modules(root, excludes)

    counts = {}
    total_drift = 0
    try:
        for module_dir in module_dirs:
            rel_module, lists, notes, buckets = module_report(
                root, module_dir)
            counts[rel_module] = {cat: len(buckets[cat])
                                  for cat in CATEGORIES
                                  if cat in buckets}
            sizes = ", ".join("%s=%d" % (kind, len(lists[kind]))
                              for kind in sorted(lists))
            extra = []
            for kind in sorted(notes):
                unresolved, globbed = notes[kind]
                if unresolved:
                    extra.append("%s unresolved=%d" % (kind, unresolved))
                if globbed:
                    extra.append("%s globbed=%d" % (kind, globbed))
            print("%s: %s%s" % (rel_module, sizes,
                                " (%s)" % ", ".join(extra) if extra else ""))
            for cat in CATEGORIES:
                if cat not in buckets or not buckets[cat]:
                    continue
                total_drift += len(buckets[cat])
                print("  %s: %d" % (cat, len(buckets[cat])))
                for path in buckets[cat][:args.max_list]:
                    print("    %s" % path)
                if args.max_list and len(buckets[cat]) > args.max_list:
                    print("    ... and %d more"
                          % (len(buckets[cat]) - args.max_list))
    except ValueError as exc:
        print("error: %s" % exc, file=sys.stderr)
        return 2

    print("check-source-parity: %d module(s), %d drift entr%s"
          % (len(module_dirs), total_drift,
             "y" if total_drift == 1 else "ies"))

    if args.write_baseline:
        with open(args.write_baseline, "w", encoding="utf-8") as fh:
            json.dump(counts, fh, indent=2, sort_keys=True)
            fh.write("\n")
        print("check-source-parity: baseline written to %s"
              % args.write_baseline)
        return 0

    if args.baseline:
        try:
            with open(args.baseline, "r", encoding="utf-8") as fh:
                baseline = json.load(fh)
        except (OSError, ValueError) as exc:
            print("error: cannot read baseline: %s" % exc, file=sys.stderr)
            return 2
        grew = []
        for module, cats in sorted(counts.items()):
            for cat, count in sorted(cats.items()):
                allowed = baseline.get(module, {}).get(cat)
                if allowed is None:
                    if count:
                        grew.append("%s %s=%d (not in baseline)"
                                    % (module, cat, count))
                elif count > allowed:
                    grew.append("%s %s=%d > baseline %d"
                                % (module, cat, count, allowed))
        if grew:
            for line in grew:
                print("check-source-parity: DRIFT GREW: %s" % line,
                      file=sys.stderr)
            return 1
        print("check-source-parity: drift within baseline")
        return 0

    if args.strict and total_drift:
        print("check-source-parity: FAIL (%d drift entries, --strict)"
              % total_drift, file=sys.stderr)
        return 1
    return 0


if __name__ == "__main__":
    sys.exit(main())
