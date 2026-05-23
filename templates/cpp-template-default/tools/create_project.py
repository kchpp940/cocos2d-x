#!/usr/bin/env python3
# -*- coding: utf-8 -*-
"""
create_project.py —— cocos2d-x C++ 模板项目创建器。

此脚本实现 `cocos new` 命令的核心功能：
  1. 读取 cocos-project-template.json 配置
  2. 复制模板文件到目标目录
  3. 执行项目名/包名替换
  4. 运行 post_validate 后处理（默认自动自检）

作为 cocos console 的轻量替代，不依赖外部工具链。

用法：
    python create_project.py --name MyGame --package com.example.mygame --output /path/to/output

    # 使用默认参数创建到临时目录
    python create_project.py

    # 跳过自检
    python create_project.py --name MyGame --no-validate
"""

import argparse
import json
import os
import shutil
import subprocess
import sys
import tempfile
from typing import List


TEMPLATE_DIR = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))


def copy_template(src_dir: str, dst_dir: str) -> None:
    print(f"  [COPY] 复制模板: {src_dir}")
    if os.path.exists(dst_dir):
        shutil.rmtree(dst_dir)

    exclude_files = {"test_validate.py", "demo_failure_cases.py", "simulate_cocos_new.py"}
    exclude_dirs = {"__pycache__", ".DS_Store"}

    for item in os.listdir(src_dir):
        src_path = os.path.join(src_dir, item)
        dst_path = os.path.join(dst_dir, item)

        if item in exclude_files:
            continue

        if os.path.isdir(src_path):
            shutil.copytree(src_path, dst_path, ignore=shutil.ignore_patterns(*exclude_dirs))
        elif item not in exclude_files:
            shutil.copy2(src_path, dst_path)


def replace_in_files(project_dir: str, old_text: str, new_text: str, files: List[str]) -> None:
    for rel_path in files:
        full_path = os.path.join(project_dir, rel_path)
        if not os.path.exists(full_path):
            continue
        with open(full_path, "r", encoding="utf-8") as f:
            content = f.read()
        if old_text in content:
            content = content.replace(old_text, new_text)
            with open(full_path, "w", encoding="utf-8") as f:
                f.write(content)
            print(f"    ✓ {rel_path}")


def update_modules_json(project_dir: str, project_name: str, package_name: str) -> None:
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


def run_post_validate(project_dir: str, template_config: dict) -> int:
    do_default = template_config.get("do_default", {})
    post_validate = do_default.get("post_validate")

    if not post_validate:
        print("  [SKIP] 未配置 post_validate")
        return 0

    script_rel = post_validate.get("script", "")
    if not script_rel:
        print("  [SKIP] post_validate 未指定脚本")
        return 0

    script_path = os.path.join(project_dir, script_rel)
    if not os.path.exists(script_path):
        print(f"  [WARN] post_validate 脚本不存在: {script_path}")
        return 0

    description = post_validate.get("description", "运行后处理")
    args = post_validate.get("args", [])

    print(f"\n  [POST] {description}")
    print("=" * 70)
    cmd = [sys.executable, script_path] + args
    result = subprocess.run(cmd, text=True, cwd=project_dir)
    print("=" * 70)
    return result.returncode


def create_project(project_name: str, package_name: str, output_dir: str) -> int:
    print("=" * 70)
    print(f"  cocos2d-x 项目创建")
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
    old_name = rename_config.get("src_project_name", "HelloCpp")
    files = rename_config.get("files", [])
    replace_in_files(output_dir, old_name, project_name, files)

    # Step 4: 替换包名
    print("\n[Step 4] 替换包名")
    pkg_config = do_default.get("project_replace_package_name", {})
    old_pkg = pkg_config.get("src_package_name", "org.cocos2dx.hellocpp")
    files = pkg_config.get("files", [])
    replace_in_files(output_dir, old_pkg, package_name, files)

    # Step 5: 更新 modules.json
    print("\n[Step 5] 更新项目配置")
    update_modules_json(output_dir, project_name, package_name)

    # Step 6: 运行 post_validate
    print("\n[Step 6] 后处理 (自动自检)")
    validate_result = run_post_validate(output_dir, template_config)

    print("\n" + "=" * 70)
    if validate_result == 0:
        print("  ✓ 项目创建完成，自检通过！")
    else:
        print("  ✗ 项目创建完成，但自检发现问题")
    print(f"  项目路径: {output_dir}")
    print("=" * 70)

    return validate_result


def main():
    ap = argparse.ArgumentParser(description="cocos2d-x C++ 项目创建器")
    ap.add_argument("--name", "-n", default="MyGame", help="项目名")
    ap.add_argument("--package", "-k", default="com.example.mygame", help="包名")
    ap.add_argument("--output", "-p", default="", help="输出目录 (默认临时目录)")
    ap.add_argument("--keep", action="store_true", default=True, help="保留输出目录")
    args = ap.parse_args()

    if args.output:
        output_dir = os.path.abspath(args.output)
    else:
        output_dir = tempfile.mkdtemp(prefix=f"cocos_{args.name}_")

    result = create_project(args.name, args.package, output_dir)
    return result


if __name__ == "__main__":
    sys.exit(main())
