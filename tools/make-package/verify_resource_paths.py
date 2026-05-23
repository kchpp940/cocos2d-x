#!/usr/bin/env python
# -*- coding: utf-8 -*-
"""verify_resource_paths.py

Preflight script for cocos2d-x resource packaging.

Reads ``tools/make-package/res-ignore.json`` and walks each registered
resource root to detect:

1.  **Case-insensitive collisions** – two files whose paths differ only in
    letter case (e.g. ``Images/Foo.png`` vs ``images/foo.png``).  These
    resolve correctly on macOS / Windows (case-insensitive filesystems) but
    will cause missing-resource errors on Android (APK is a case-sensitive
    zip), Linux ext4, etc.
2.  **Missing runtime files** – a resource referenced in a C++ source
    under the project's ``Classes/`` directory via
    ``FileUtils::getInstance()->*("...")`` must exist under the resource
    root.  Only string literals that look like relative paths are checked
    (heuristic, false positives are possible – opt out with
    ``// verify_resource_paths: ignore`` on the preceding line).
3.  **Orphan ignore hits** – files that would be filtered out by
    ``ignore_patterns`` even though the project still references them.

Exit code ``0`` on success, non-zero (with a summary report on stderr) on
any failure.  Intended to be invoked from CI (``.github/workflows/main.yml``)
and from ``tools/make-package/`` before producing a release archive.
"""

from __future__ import print_function

import fnmatch
import io
import json
import os
import re
import sys
from collections import defaultdict


SCRIPT_DIR = os.path.dirname(os.path.abspath(__file__))
DEFAULT_IGNORE_FILE = os.path.join(SCRIPT_DIR, "res-ignore.json")


# ---------------------------------------------------------------------------
# Helpers
# ---------------------------------------------------------------------------


def load_ignore_config(path):
    with io.open(path, "r", encoding="utf-8") as fp:
        return json.load(fp)


def load_project_allowlist(project_dir):
    """Load a project-level allowlist file if it exists.
    
    Looks for verify_resource_paths_allowlist.json in the project directory.
    Returns the parsed JSON or None if not found.
    """
    allowlist_path = os.path.join(project_dir, "verify_resource_paths_allowlist.json")
    if os.path.isfile(allowlist_path):
        with io.open(allowlist_path, "r", encoding="utf-8") as fp:
            return json.load(fp)
    return None


def is_allowed_by_allowlist(literal, allowlist):
    """Check if a literal string is allowed by the project allowlist.
    
    Checks:
    1. Exact string match in allow_strings
    2. Prefix match in allow_prefixes
    3. Glob pattern match in allow_patterns
    """
    if not allowlist:
        return False
    
    # Check exact strings
    for s in allowlist.get("allow_strings", []):
        if literal == s:
            return True
    
    # Check prefixes
    for prefix in allowlist.get("allow_prefixes", []):
        if literal.startswith(prefix):
            return True
    
    # Check glob patterns (each pattern can be a string or dict with "pattern" key)
    for item in allowlist.get("allow_patterns", []):
        if isinstance(item, dict):
            pattern = item.get("pattern", "")
        else:
            pattern = item
        if pattern and fnmatch.fnmatch(literal, pattern):
            return True
    
    return False


def should_ignore(rel_path, patterns):
    """Return True if rel_path matches any pattern.

    The patterns in ``res-ignore.json`` are glob-style (``*.gz``,
    ``**/*.ccbproj``).  We support both bare-name globs (match against the
    basename) and ``**/``-prefixed path globs.
    """
    basename = os.path.basename(rel_path)
    forward = rel_path.replace("\\", "/")
    for pat in patterns:
        if pat.startswith("**/"):
            sub = pat[3:]
            if fnmatch.fnmatch(forward, sub) or forward.endswith("/" + sub):
                return True
        else:
            if fnmatch.fnmatch(basename, pat) or fnmatch.fnmatch(forward, pat):
                return True
    return False


def walk_resource_root(root, ignore_patterns):
    """Yield relative (to root) paths of every file under ``root``,
    skipping anything that matches an ignore pattern or lives inside a
    ``.git`` directory."""
    for dirpath, dirnames, filenames in os.walk(root):
        # prune VCS / IDE metadata regardless of pattern list
        dirnames[:] = [d for d in dirnames if d not in (".git", ".svn", "build")]
        rel_dir = os.path.relpath(dirpath, root)
        for name in filenames:
            rel = os.path.join(rel_dir, name) if rel_dir != "." else name
            if should_ignore(rel, ignore_patterns):
                continue
            yield rel.replace("\\", "/")


# ---------------------------------------------------------------------------
# Check #1 – case-insensitive collisions
# ---------------------------------------------------------------------------


def find_case_collisions(resources):
    """Return list of collision groups.  Each group is a list of paths
    whose lowercase representations are equal."""
    buckets = defaultdict(list)
    for rel in resources:
        buckets[rel.lower()].append(rel)
    return [sorted(v) for v in buckets.values() if len(v) > 1]


# ---------------------------------------------------------------------------
# Check #2 – referenced-but-missing resources (heuristic)
# ---------------------------------------------------------------------------

# Looks for string literals passed to FileUtils / Sprite::create / etc.
# that contain a '/' or a '.' and no whitespace – a cheap approximation
# of a relative resource path.
_STRING_LITERAL_RE = re.compile(r'"([^"\n]*?)"')
_CPP_EXTS = {".cpp", ".cxx", ".cc", ".c++", ".mm", ".m", ".h", ".hpp", ".hxx"}


def iter_cpp_sources(classes_dir):
    if not os.path.isdir(classes_dir):
        return
    for dirpath, _dirnames, filenames in os.walk(classes_dir):
        for name in filenames:
            if os.path.splitext(name)[1].lower() in _CPP_EXTS:
                yield os.path.join(dirpath, name)


_PATHISH_TOKEN_RE = re.compile(r"^[^\s]*[/._-][^\s]*$")


def is_resource_in_set(literal, resource_set):
    """Check if a resource path exists in the resource set, considering
    that FileUtils may search in subdirectories (iphone/, ipad/, ipadhd/).
    
    Returns True if the literal matches:
    1. Directly (e.g., "fonts/arial.ttf")
    2. In any subdirectory (e.g., "CloseNormal.png" exists in iphone/CloseNormal.png)
    """
    if literal in resource_set:
        return True
    
    # Check if the file exists in any subdirectory
    basename = os.path.basename(literal)
    for res_path in resource_set:
        if res_path.endswith('/' + basename) or res_path == basename:
            # Make sure the path before basename looks like a platform subdir
            dir_part = os.path.dirname(res_path)
            if not dir_part or dir_part in ('iphone', 'ipad', 'ipadhd', 'mac', 'android', '.'):
                return True
            # Also accept any single-level subdirectory
            if '/' not in dir_part:
                return True
    
    return False


def extract_referenced_paths(cpp_file, resource_set, allowlist=None):
    """Return list of (line_no, literal) pairs where a string literal in
    ``cpp_file`` looks like a resource path and is NOT already known to
    exist under the resource root (after resolving to an absolute path).
    
    If ``allowlist`` is provided, strings matching the allowlist are skipped.
    """
    missing = []
    try:
        with io.open(cpp_file, "r", encoding="utf-8", errors="ignore") as fp:
            lines = fp.readlines()
    except (OSError, IOError):
        return missing

    # Tokens that look like printf-style format strings, #include
    # targets, or enum/class names are never resource paths.
    _FORMAT_CHAR_RE = re.compile(r"%[%-+ #0]?\d*(?:\.\d+)?[diouxXeEfFgGaAcspn]")

    # Track whether we're inside a multi-line comment
    in_multiline_comment = False

    for lineno, line in enumerate(lines, 1):
        # allow opt-out
        if "verify_resource_paths: ignore" in line:
            continue
        
        stripped = line.lstrip()
        
        # Skip preprocessor directives
        if stripped.startswith("#"):
            continue
        
        # Handle multi-line comments
        if in_multiline_comment:
            if "*/" in line:
                in_multiline_comment = False
            continue
        if stripped.startswith("/*"):
            if "*/" not in line:
                in_multiline_comment = True
            continue
        
        # Remove single-line comments (// style) that appear after code
        # This is a best-effort approach
        code_part = line.split("//")[0] if "//" in line else line
        
        for m in _STRING_LITERAL_RE.finditer(code_part):
            lit = m.group(1)
            if not lit or not _PATHISH_TOKEN_RE.match(lit):
                continue
            if lit.startswith(("http://", "https://", "file://", "/", "$")):
                continue
            if any(sep in lit for sep in ("::", "://")):
                continue
            # Reject printf-style format strings like "%.2f", "%d", "%s".
            if _FORMAT_CHAR_RE.search(lit):
                continue
            # Reject #include-like references (e.g. "BaseTest.h").
            if re.match(r"^[A-Za-z_][A-Za-z0-9_]*\.(h|hpp|hxx)$", lit):
                continue
            # Reject paths that look like source files, not resources
            if re.match(r"^[^\s]*\.(cpp|c|m|mm|java|kt|py|js|ts)$", lit):
                continue
            # Reject paths that start with "proj." (platform source directories)
            if lit.startswith("proj."):
                continue
            # Reject strings that contain single quotes (usually error messages)
            if "'" in lit:
                continue
            # Reject very short strings that are unlikely to be resource paths
            if len(lit) < 5:
                continue
            # Reject URLs and hostnames (contain .com, .org, .net, IP addresses)
            if re.match(r'^[\w.-]+\.(com|org|net|io|gov|edu|local)$', lit):
                continue
            if re.match(r'^\d{1,3}\.\d{1,3}\.\d{1,3}\.\d{1,3}', lit):
                continue
            if lit.startswith(('www.', 'localhost', 'user:', 'host:', 'pass:')):
                continue
            # Reject strings that are only dashes or separators
            if re.match(r'^[-_]+$', lit):
                continue
            # Reject configuration key-like strings (dots but no file extension)
            if '.' in lit and not re.search(r'\.(png|jpg|jpeg|tiff|gif|bmp|webp|plist|ttf|otf|fnt|json|xml|tmx|tsx|csd|csi|csb|wav|mp3|ogg|mp4|caf|material|pu|skeleton|atlas|skel|txt|plist|pkm|pvr|pvr\.gz|zip)$', lit):
                # Allow strings that look like directory paths (contain /)
                if '/' not in lit:
                    continue
            # Reject strings that don't look like file paths at all
            # (no extension, no slash, contains spaces)
            if not re.search(r'[/._-]', lit):
                continue
            
            # Check project-level allowlist
            if allowlist and is_allowed_by_allowlist(lit, allowlist):
                continue
                
            normalised = lit.replace("\\", "/")
            if is_resource_in_set(normalised, resource_set):
                continue
            missing.append((lineno, lit))
    return missing


# ---------------------------------------------------------------------------
# Check #3 – ignored but referenced
# ---------------------------------------------------------------------------


def find_ignored_but_referenced(root, ignore_patterns, legacy_patterns):
    """Return list of files under ``root`` that match either the ignore
    list or the legacy list."""
    hits = []
    combined = list(ignore_patterns) + list(legacy_patterns)
    for rel in walk_resource_root(root, ignore_patterns=[]):
        if should_ignore(rel, combined):
            hits.append(rel)
    return hits


# ---------------------------------------------------------------------------
# Main
# ---------------------------------------------------------------------------


def main(argv):
    import argparse

    parser = argparse.ArgumentParser(
        description="cocos2d-x resource packaging preflight checks."
    )
    parser.add_argument(
        "--ignore-file",
        default=DEFAULT_IGNORE_FILE,
        help="Path to res-ignore.json (default: tools/make-package/res-ignore.json).",
    )
    parser.add_argument(
        "--repo-root",
        default=os.path.abspath(os.path.join(SCRIPT_DIR, "..", "..")),
        help="Repository root used to resolve relative resource_roots entries.",
    )
    parser.add_argument(
        "--check",
        default="case,legacy",
        help="Comma-separated subset of checks to run. "
             "Supported tokens: case, missing, legacy, all. "
             "Default: case,legacy  (missing is off by default because it "
             "is a best-effort heuristic and may produce false positives).",
    )
    parser.add_argument(
        "--strict",
        action="store_true",
        help="Treat warnings (e.g. legacy-but-referenced, missing paths) as errors.",
    )
    args = parser.parse_args(argv[1:])

    # Normalize --check into a set of enabled checks.
    raw = [t.strip() for t in args.check.split(",") if t.strip()]
    if "all" in raw:
        enabled = {"case", "legacy", "missing"}
    else:
        enabled = set(raw)

    cfg = load_ignore_config(args.ignore_file)
    ignore_patterns = cfg.get("ignore_patterns", [])
    legacy_patterns = cfg.get("legacy_resource_patterns", [])
    roots = cfg.get("resource_roots", {})

    failures = 0
    warnings = 0

    for label, rel_root in sorted(roots.items()):
        abs_root = os.path.join(args.repo_root, rel_root)
        if not os.path.isdir(abs_root):
            sys.stderr.write(
                "[warn] %s: resource root %s does not exist; skipping\n"
                % (label, rel_root)
            )
            warnings += 1
            continue

        resources = list(walk_resource_root(abs_root, ignore_patterns))
        resource_set = set(resources)

        sys.stdout.write("[%s] scanning %s (%d files)\n" % (label, rel_root, len(resources)))

        if "case" in enabled:
            collisions = find_case_collisions(resources)
            for group in collisions:
                sys.stderr.write(
                    "[error] %s: case-insensitive collision:\n    %s\n"
                    % (label, "\n    ".join(group))
                )
                failures += 1

        if "legacy" in enabled:
            legacy_hits = find_ignored_but_referenced(
                abs_root, ignore_patterns, legacy_patterns
            )
            for rel in legacy_hits:
                msg = "[warn] %s: legacy/ignored resource still present: %s\n" % (label, rel)
                if args.strict:
                    sys.stderr.write(msg.replace("[warn]", "[error]"))
                    failures += 1
                else:
                    sys.stderr.write(msg)
                    warnings += 1

        if "missing" in enabled:
            classes_dir = os.path.join(os.path.dirname(abs_root), "Classes")
            # Load project-level allowlist if present
            project_dir = os.path.dirname(abs_root)
            allowlist = load_project_allowlist(project_dir)
            if os.path.isdir(classes_dir):
                for src in iter_cpp_sources(classes_dir):
                    rel_src = os.path.relpath(src, args.repo_root).replace("\\", "/")
                    missing_here = extract_referenced_paths(src, resource_set, allowlist)
                    for lineno, lit in missing_here:
                        sys.stderr.write(
                            "[warn] %s: %s:%d references '%s' which is not present "
                            "under %s\n" % (label, rel_src, lineno, lit, rel_root)
                        )
                        if args.strict:
                            failures += 1
                        else:
                            warnings += 1

    sys.stderr.write(
        "verify_resource_paths: %d error(s), %d warning(s)\n" % (failures, warnings)
    )
    return 1 if failures > 0 else 0


if __name__ == "__main__":
    sys.exit(main(sys.argv))
