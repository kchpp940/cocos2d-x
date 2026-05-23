#!/usr/bin/env python3
# -*- coding: utf-8 -*-
"""
simulate_cocos_new.py —— 模拟 `cocos new` 命令的项目创建流程。

此脚本展示从模板复制到项目自检的完整流程，用于验证：
  1. 模板文件复制
  2. 项目名/包名替换
  3. gen_project_modules.py 生成配置文件
  4. validate_project.py 自动自检

用法：
    python simulate_cocos_new.py --name MyNewGame --package com.example.mynewgame --output /tmp/test_new_project
"""

import argparse
import json
import os
import re
import shutil
import subprocess
import sys
import tempfile
from typing import Dict, List


TEMPLATE_DIR = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))  # 模板根目录
TOOLS_DIR = os.path.join(TEMPLATE_DIR, "tools")
GEN_SCRIPT = os.path.join(TOOLS_DIR, "gen_project_modules.py")
VALIDATE_SCRIPT = os.path.join(TOOLS_DIR, "validate_project.py")


def copy_template(src_dir: str, dst_dir: str) -> None:
    print(f"  [COPY] 复制模板: {src_dir} -> {dst_dir}")
    if os.path.exists(dst_dir):
        shutil.rmtree(dst_dir)

    # 复制目录结构（排除 tools 目录的脚本，稍后单独处理）
    exclude_files = {"gen_project_modules.py", "validate_project.py", "test_validate.py", "simulate_cocos_new.py"}
    exclude_dirs = {"__pycache__", ".DS_Store"}

    for item in os.listdir(src_dir):
        src_path = os.path.join(src_dir, item)
        dst_path = os.path.join(dst_dir, item)

        if item in exclude_dirs:
            continue

        if os.path.isdir(src_path):
            shutil.copytree(src_path, dst_path, ignore=shutil.ignore_patterns(*exclude_dirs))
        elif item not in exclude_files:
            shutil.copy2(src_path, dst_path)

    # 复制 tools 目录中的脚本
    tools_dst = os.path.join(dst_dir, "tools")
    os.makedirs(tools_dst, exist_ok=True)
    for script in ["gen_project_modules.py", "validate_project.py"]:
        src_script = os.path.join(src_dir, "tools", script)
        dst_script = os.path.join(tools_dst, script)
        if os.path.exists(src_script):
            shutil.copy2(src_script, dst_script)


def replace_project_name(project_dir: str, old_name: str, new_name: str, files: List[str]) -> None:
    print(f"  [RENAME] 替换项目名: {old_name} -> {new_name}")
    for rel_path in files:
        full_path = os.path.join(project_dir, rel_path)
        if not os.path.exists(full_path):
            continue
        content = ""
        with open(full_path, "r", encoding="utf-8") as f:
            content = f.read()
        if old_name in content:
            content = content.replace(old_name, new_name)
            with open(full_path, "w", encoding="utf-8") as f:
                f.write(content)
            print(f"    ✓ {rel_path}")


def replace_package_name(project_dir: str, old_pkg: str, new_pkg: str, files: List[str]) -> None:
    print(f"  [RENAME] 替换包名: {old_pkg} -> {new_pkg}")
    for rel_path in files:
        full_path = os.path.join(project_dir, rel_path)
        if not os.path.exists(full_path):
            continue
        content = ""
        with open(full_path, "r", encoding="utf-8") as f:
            content = f.read()
        if old_pkg in content:
            content = content.replace(old_pkg, new_pkg)
            with open(full_path, "w", encoding="utf-8") as f:
                f.write(content)
            print(f"    ✓ {rel_path}")


def update_modules_json(project_dir: str, project_name: str, package_name: str) -> None:
    print(f"  [CONFIG] 更新 modules.json")
    modules_path = os.path.join(project_dir, "modules.json")
    if not os.path.exists(modules_path):
        return

    with open(modules_path, "r", encoding="utf-8") as f:
        config = json.load(f)

    config.setdefault("project", {})
    config["project"]["package_name"] = package_name
    config["project"]["app_name_cmake"] = project_name
    config["project"]["app_name_android"] = project_name
    config["project"]["app_activity_class"] = f"{package_name}.AppActivity"

    with open(modules_path, "w", encoding="utf-8") as f:
        json.dump(config, f, indent=2, ensure_ascii=False)


def run_gen_modules(project_dir: str) -> bool:
    print(f"\n  [GEN] 运行 gen_project_modules.py")
    cmd = [sys.executable, GEN_SCRIPT, "--project", project_dir, "--no-validate"]
    result = subprocess.run(cmd, capture_output=True, text=True)
    print(result.stdout)
    if result.returncode != 0:
        print(f"[ERROR] gen_project_modules.py 执行失败:\n{result.stderr}")
        return False
    return True


def run_validate(project_dir: str) -> int:
    print(f"\n  [VALIDATE] 运行 validate_project.py (项目自检)")
    print("=" * 70)
    cmd = [sys.executable, VALIDATE_SCRIPT, "--project", project_dir]
    result = subprocess.run(cmd, text=True)
    print("=" * 70)
    return result.returncode


def create_new_project(project_name: str, package_name: str, output_dir: str) -> int:
    print("=" * 70)
    print(f"  模拟 `cocos new` 创建项目")
    print(f"  项目名: {project_name}")
    print(f"  包名:   {package_name}")
    print(f"  输出:   {output_dir}")
    print("=" * 70)

    # Step 1: 复制模板
    print("\n[Step 1] 复制模板文件")
    copy_template(TEMPLATE_DIR, output_dir)

    # Step 2: 读取模板配置
    print("\n[Step 2] 读取模板配置")
    template_config_path = os.path.join(TEMPLATE_DIR, "cocos-project-template.json")
    with open(template_config_path, "r", encoding="utf-8") as f:
        template_config = json.load(f)

    do_default = template_config.get("do_default", {})

    # Step 3: 替换项目名
    print("\n[Step 3] 替换项目名")
    rename_config = do_default.get("project_replace_project_name", {})
    replace_project_name(
        output_dir,
        rename_config.get("src_project_name", "HelloCpp"),
        project_name,
        rename_config.get("files", [])
    )

    # Step 4: 替换包名
    print("\n[Step 4] 替换包名")
    pkg_config = do_default.get("project_replace_package_name", {})
    replace_package_name(
        output_dir,
        pkg_config.get("src_package_name", "org.cocos2dx.hellocpp"),
        package_name,
        pkg_config.get("files", [])
    )

    # Step 5: 更新 modules.json
    print("\n[Step 5] 更新项目配置")
    update_modules_json(output_dir, project_name, package_name)

    # Step 6: 运行 gen_project_modules.py
    print("\n[Step 6] 生成模块配置")
    if not run_gen_modules(output_dir):
        return 1

    # Step 7: 运行自检（模拟 cocos new 后的自动检查）
    print("\n[Step 7] 项目自检 (自动执行)")
    validate_result = run_validate(output_dir)

    print("\n" + "=" * 70)
    if validate_result == 0:
        print("  ✓ 项目创建完成，自检通过！")
    else:
        print("  ⚠ 项目创建完成，但自检发现问题，请查看上方报告")
    print("=" * 70)

    return validate_result


def main():
    ap = argparse.ArgumentParser(description="模拟 cocos new 创建项目并自动自检")
    ap.add_argument("--name", default="MyGame", help="项目名")
    ap.add_argument("--package", default="com.example.mygame", help="包名")
    ap.add_argument("--output", default="", help="输出目录 (默认临时目录)")
    ap.add_argument("--keep", action="store_true", help="保留输出目录 (不自动清理)")
    args = ap.parse_args()

    if args.output:
        output_dir = os.path.abspath(args.output)
    else:
        output_dir = tempfile.mkdtemp(prefix=f"cocos_new_{args.name}_")

    result = create_new_project(args.name, args.package, output_dir)

    if not args.keep and not args.output:
        print(f"\n[CLEANUP] 清理临时目录: {output_dir}")
        shutil.rmtree(output_dir, ignore_errors=True)
    elif args.keep:
        print(f"\n[INFO] 项目保留在: {output_dir}")

    return result


if __name__ == "__main__":
    sys.exit(main())
