#!/usr/bin/env python
# -*- coding: utf-8 -*-
"""sync_folder.py

Copy a source directory into a destination directory, overwriting only when
the destination is missing or older than the source.

Used as the CMake helper behind ``cocos_copy_target_res``
(see ``cmake/Modules/CocosBuildHelpers.cmake``) to keep
``bin/<app>/Resources`` in sync with ``<project>/Resources`` on
Linux and Windows desktop builds.

New in v4.x: an ``--ignore-file`` argument can point at
``tools/make-package/res-ignore.json``.  When supplied, the
``ignore_patterns`` declared in that JSON are honoured so that the files
copied into the binary output directory match the Android assets bundle
(see each project's ``proj.android/app/build.gradle``) exactly.  This is
the last piece of the "one resource root" rule – see
``docs/RELEASE_ENGINEERING.md`` § "Resource Packaging".
"""

import fnmatch
import io
import json
import os
import shutil
import sys
import time
import subprocess


copy_files = []
update_files = 0
create_files = 0
_IGNORE_PATTERNS = []
_IGNORE_BASENAMES = set()


def load_ignore_file(path):
    if not path:
        return
    try:
        with io.open(path, "r", encoding="utf-8") as fp:
            cfg = json.load(fp)
    except (OSError, IOError, ValueError) as exc:
        sys.stderr.write(
            "[sync_folder] warn: could not read ignore file %s: %s\n" % (path, exc)
        )
        return
    for pat in cfg.get("ignore_patterns", []):
        # Patterns without a path separator apply to the basename; those
        # containing '/' or '**/' apply to the full relative path.
        if "/" in pat or pat.startswith("*") and not pat.startswith("**/"):
            _IGNORE_PATTERNS.append(pat)
        else:
            _IGNORE_BASENAMES.add(pat)


def is_ignored(name, rel_path):
    if name in _IGNORE_BASENAMES:
        return True
    if name.startswith(".") and name in (".DS_Store", ".git", ".gitignore", ".gitkeep", ".svn"):
        return True
    forward = rel_path.replace("\\", "/")
    for pat in _IGNORE_PATTERNS:
        if pat.startswith("**/"):
            sub = pat[3:]
            if fnmatch.fnmatch(forward, sub) or forward.endswith("/" + sub):
                return True
        elif fnmatch.fnmatch(name, pat) or fnmatch.fnmatch(forward, pat):
            return True
    return False


def copy_if_newer(src, dst):
    global update_files
    global create_files
    if not os.path.exists(dst):
        shutil.copy(src, dst)
        copy_files.append("Create " + dst)
        create_files = create_files + 1
    else:
        stat_src = os.stat(src)
        stat_dst = os.stat(dst)
        if stat_src.st_mtime > stat_dst.st_mtime:
            shutil.copy(src, dst)
            copy_files.append("Update  " + dst)
            update_files = update_files + 1


def compile_lua(src, dst, luajit_command):
    command = '%s -b "%s" "%s"' % (luajit_command, src, dst)
    print("  Compiling %s " % src)
    ret = subprocess.call(command, shell=True, cwd=os.path.dirname(luajit_command))
    if ret != 0:
        print("[error]: %s : failed to compile lua script %s" % (__file__, src))


def compile_if_newer(src, dst, cmd):
    global update_files
    global create_files
    if src.split(".")[-1] != "lua":
        return
    dst = dst.strip() + "c"
    if not os.path.exists(dst):
        compile_lua(src, dst, cmd)
        copy_files.append("Create " + dst)
        create_files = create_files + 1
    else:
        stat_src = os.stat(src)
        stat_dst = os.stat(dst)
        if stat_src.st_mtime > stat_dst.st_mtime:
            compile_lua(src, dst, cmd)
            copy_files.append("Update  " + dst)
            update_files = update_files + 1


def sync_folder(src_dir, dst_dir, luajit, need_compile, root=None, prefix=""):
    if root is None:
        root = src_dir
    if os.path.isfile(src_dir):
        rel = os.path.relpath(src_dir, root)
        if is_ignored(os.path.basename(src_dir), rel):
            return
        parent = os.path.dirname(dst_dir)
        if parent and not os.path.exists(parent):
            os.makedirs(parent)
        if luajit and need_compile:
            compile_if_newer(src_dir, dst_dir, luajit)
        else:
            copy_if_newer(src_dir, dst_dir)
    elif os.path.isdir(src_dir):
        names = sorted(os.listdir(src_dir))
        for name in names:
            if name.startswith(".") and name in (".git", ".svn", ".DS_Store"):
                continue
            src = os.path.join(src_dir, name)
            dst = os.path.join(dst_dir, name)
            rel = os.path.relpath(src, root)
            if is_ignored(name, rel):
                continue
            sync_folder(src, dst, luajit, need_compile, root, prefix + name + "/")
    else:
        print("[warning] %s: src file %s is bad" % (__file__, src_dir))


if __name__ == "__main__":
    from argparse import ArgumentParser
    parser = ArgumentParser()
    parser.add_argument("-s", dest="src_dir", required=True,
                        help="Source folder or file to sync.")
    parser.add_argument("-d", dest="dst_dir", required=True,
                        help="Destination folder or file.")
    parser.add_argument("-l", dest="luajit", default=None,
                        help="Optional luajit binary path (lua-script projects).")
    parser.add_argument("-m", dest="mode", default=None,
                        help="Build configuration (Debug skips luacompile).")
    parser.add_argument("--ignore-file", dest="ignore_file", default=None,
                        help="Path to tools/make-package/res-ignore.json.  If "
                             "omitted, only the built-in VCS metadata is skipped.")
    (args, _unkonw) = parser.parse_known_args(sys.argv)

    load_ignore_file(args.ignore_file)

    need_compile = True
    if args.mode == "Debug" and args.luajit:
        need_compile = False
        print(" -Skip luacompile in debug mode!")

    create_files = 0
    update_files = 0
    start_at = time.time()
    sync_folder(args.src_dir, args.dst_dir, args.luajit, need_compile)
    end_at = time.time()

    if len(copy_files) > 0:
        last_files = copy_files[-3:]
        for x in last_files:
            print("  %s" % x)
        if len(copy_files) > len(last_files):
            print("  ...")
        print("  %d items updated, %d items created " % (update_files, create_files))
        print("  takes %s seconds" % (end_at - start_at))
