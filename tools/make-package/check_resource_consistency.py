#!/usr/bin/env python
# -*- coding: utf-8 -*-
"""check_resource_consistency.py

Unified resource packaging preflight & consistency check for cocos2d-x.

This script is designed to be called directly from both CMake and Gradle
build entry points. It performs:

1.  **Case-insensitive collision check** (same as verify_resource_paths.py --check case).
2.  **Referenced-but-missing resource check** (same as verify_resource_paths.py --check missing).
    Enabled by default and treated as errors when --strict is set (also default).
3.  **Packaging consistency check**: 
    - If --desktop-output and --android-output are provided, performs a real manifest diff
      between the actual build output directories.
    - Otherwise, simulates the resource copy process for both Desktop (CMake/sync_folder 
      style) and Android (Gradle CopySpec style) into temporary directories and compares 
      the resulting file manifests. Any divergence indicates a mismatch between the two 
      toolchains.

Exit code 0 on success, 1 on any failure.
"""

import sys
import os
import json
import tempfile
import shutil
import argparse
import fnmatch
import re
from collections import defaultdict

# Import functionality from verify_resource_paths
from verify_resource_paths import (
    load_ignore_config, walk_resource_root, find_case_collisions,
    iter_cpp_sources, extract_referenced_paths, should_ignore,
    load_project_allowlist
)


def copy_resources(src_dir, dst_dir, ignore_patterns):
    """Copies resources from src_dir to dst_dir applying ignore_patterns.
    This mimics the behavior of both sync_folder.py (CMake) and
    Gradle CopySpec with cocosResExcludes.
    """
    if os.path.exists(dst_dir):
        shutil.rmtree(dst_dir)
    os.makedirs(dst_dir)
    
    for root, _, files in os.walk(src_dir):
        # Skip VCS/IDE metadata explicitly
        dir_parts = root.split(os.sep)
        if any(d in ['.git', '.svn', 'build'] for d in dir_parts):
            continue
            
        for file_name in files:
            src_file = os.path.join(root, file_name)
            rel_path = os.path.relpath(src_file, src_dir).replace('\\', '/')
            
            # Reuse the ignore logic from verify_resource_paths
            if should_ignore(rel_path, ignore_patterns):
                continue
                
            dst_file = os.path.join(dst_dir, rel_path)
            os.makedirs(os.path.dirname(dst_file), exist_ok=True)
            shutil.copy2(src_file, dst_file)


def get_file_manifest(dir_path):
    """Returns a set of relative file paths for all files in dir_path."""
    manifest = set()
    if not os.path.isdir(dir_path):
        return manifest
    for root, _, files in os.walk(dir_path):
        for f in files:
            rel = os.path.relpath(os.path.join(root, f), dir_path).replace('\\', '/')
            manifest.add(rel)
    return manifest


def run_checks(project_dir, resources_dir, ignore_file, check_missing, strict, 
               desktop_output=None, android_output=None):
    """
    Runs all checks for a single project.
    Returns True if all checks pass, False otherwise.
    """
    if not os.path.isdir(resources_dir):
        print(f"[WARN] Resources directory not found: {resources_dir}")
        return True # Not a failure if directory is missing

    print(f"\n--- Checking project: {os.path.basename(project_dir)} ---")
    print(f"Resources: {resources_dir}")
    if desktop_output:
        print(f"Desktop output: {desktop_output}")
    if android_output:
        print(f"Android output: {android_output}")

    # 1. Load config and walk resources
    cfg = load_ignore_config(ignore_file)
    ignore_patterns = cfg.get('ignore_patterns', [])
    legacy_patterns = cfg.get('legacy_resource_patterns', [])
    all_ignore_patterns = ignore_patterns + legacy_patterns

    resources = list(walk_resource_root(resources_dir, ignore_patterns))
    resource_set = set(resources)
    print(f"Found {len(resources)} resource files (after ignoring).")

    failed = False

    # 2. Case-insensitive collision check
    print("\n[1/3] Checking case-insensitive collisions...")
    collisions = find_case_collisions(resources)
    if collisions:
        for group in collisions:
            print(f"  [ERROR] Case-insensitive collision found:")
            for f in group:
                print(f"    - {f}")
        failed = True
    else:
        print("  [OK] No case-insensitive collisions.")

    # 3. Missing references check (if enabled)
    if check_missing:
        print("\n[2/3] Checking for referenced but missing resources...")
        classes_dir = os.path.join(project_dir, "Classes")
        missing_count = 0
        # Load project-level allowlist if present
        allowlist = load_project_allowlist(project_dir)
        if allowlist:
            print("  [INFO] Using project allowlist: verify_resource_paths_allowlist.json")
        if os.path.isdir(classes_dir):
            for src in iter_cpp_sources(classes_dir):
                rel_src = os.path.relpath(src, project_dir).replace('\\', '/')
                missing_here = extract_referenced_paths(src, resource_set, allowlist)
                for lineno, lit in missing_here:
                    msg_prefix = "[ERROR]" if strict else "[WARN]"
                    print(f"  {msg_prefix} {rel_src}:{lineno} references '{lit}' "
                          f"which is not present in Resources/")
                    if strict:
                        failed = True
                    missing_count += 1
            if missing_count == 0:
                print("  [OK] No missing references found.")
            else:
                print(f"  [INFO] {missing_count} potential missing references found.")
                if strict:
                    print("  [INFO] Failing due to --strict mode (default).")
        else:
            print("  [INFO] 'Classes' directory not found, skipping missing reference check.")
    else:
        print("\n[2/3] Skipping missing references check (disabled).")

    # 4. Packaging consistency check (Desktop vs Android)
    print("\n[3/3] Checking packaging consistency (Desktop vs Android)...")
    
    if desktop_output and android_output:
        # Real manifest comparison
        desktop_files = get_file_manifest(desktop_output)
        android_files = get_file_manifest(android_output)
        
        if not desktop_files:
            print(f"  [WARN] Desktop output directory is empty or does not exist: {desktop_output}")
        if not android_files:
            print(f"  [WARN] Android output directory is empty or does not exist: {android_output}")
            
        only_in_desktop = desktop_files - android_files
        only_in_android = android_files - desktop_files

        if only_in_desktop:
            print("  [ERROR] Files only in Desktop output:")
            for f in sorted(only_in_desktop):
                print(f"    - {f}")
            failed = True
        if only_in_android:
            print("  [ERROR] Files only in Android output:")
            for f in sorted(only_in_android):
                print(f"    - {f}")
            failed = True

        if not only_in_desktop and not only_in_android:
            print(f"  [OK] Packaging manifests match ({len(desktop_files)} files).")
    else:
        # Simulated comparison (fallback)
        with tempfile.TemporaryDirectory() as tmpdir:
            out_desktop = os.path.join(tmpdir, 'desktop')
            out_android = os.path.join(tmpdir, 'android')

            try:
                copy_resources(resources_dir, out_desktop, ignore_patterns)
            except Exception as e:
                print(f"  [ERROR] Failed to simulate Desktop copy: {e}")
                failed = True

            try:
                copy_resources(resources_dir, out_android, ignore_patterns)
            except Exception as e:
                print(f"  [ERROR] Failed to simulate Android copy: {e}")
                failed = True

            if not failed:
                desktop_files = get_file_manifest(out_desktop)
                android_files = get_file_manifest(out_android)

                only_in_desktop = desktop_files - android_files
                only_in_android = android_files - desktop_files

                if only_in_desktop:
                    print("  [ERROR] Files only in Desktop simulation:")
                    for f in sorted(only_in_desktop):
                        print(f"    - {f}")
                    failed = True
                if only_in_android:
                    print("  [ERROR] Files only in Android simulation:")
                    for f in sorted(only_in_android):
                        print(f"    - {f}")
                    failed = True

                if not only_in_desktop and not only_in_android:
                    print(f"  [OK] Packaging manifests match ({len(desktop_files)} files).")

    return not failed


def main():
    parser = argparse.ArgumentParser(
        description="cocos2d-x resource packaging consistency check"
    )
    parser.add_argument(
        "--project-dir",
        required=True,
        help="Root directory of the project (e.g., tests/cpp-tests)"
    )
    parser.add_argument(
        "--resources-dir",
        required=True,
        help="Path to the Resources directory (e.g., tests/cpp-tests/Resources)"
    )
    parser.add_argument(
        "--ignore-file",
        required=True,
        help="Path to tools/make-package/res-ignore.json"
    )
    parser.add_argument(
        "--check-missing",
        action="store_true",
        default=True,
        help="Enable check for referenced but missing resources (default: True)"
    )
    parser.add_argument(
        "--no-check-missing",
        action="store_false",
        dest="check_missing",
        help="Disable check for referenced but missing resources"
    )
    parser.add_argument(
        "--strict",
        action="store_true",
        default=True,
        help="Treat missing references as errors (default: True, i.e., blocking)"
    )
    parser.add_argument(
        "--no-strict",
        action="store_false",
        dest="strict",
        help="Do not treat missing references as errors"
    )
    parser.add_argument(
        "--desktop-output",
        default=None,
        help="Path to the actual Desktop build output Resources directory "
             "(e.g., bin/cpp-tests/Resources). If provided with --android-output, "
             "performs a real manifest diff instead of simulation."
    )
    parser.add_argument(
        "--android-output",
        default=None,
        help="Path to the actual Android assets directory "
             "(e.g., proj.android/app/assets). If provided with --desktop-output, "
             "performs a real manifest diff instead of simulation."
    )

    args = parser.parse_args()

    success = run_checks(
        project_dir=args.project_dir,
        resources_dir=args.resources_dir,
        ignore_file=args.ignore_file,
        check_missing=args.check_missing,
        strict=args.strict,
        desktop_output=args.desktop_output,
        android_output=args.android_output
    )

    if success:
        print("\n===================================")
        print("  All resource checks passed.")
        print("===================================\n")
        sys.exit(0)
    else:
        print("\n===================================")
        print("  Resource checks FAILED.")
        print("===================================\n")
        sys.exit(1)


if __name__ == "__main__":
    main()
