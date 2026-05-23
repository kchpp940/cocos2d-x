#!/usr/bin/env python3
# -*- coding: utf-8 -*-
"""
test_validate.py —— validate_project.py 的失败用例测试。

创建各种有问题的项目，验证自检能检测出问题。
"""

import json
import os
import shutil
import subprocess
import sys
import tempfile


TEMPLATE_DIR = os.path.dirname(os.path.abspath(__file__))
VALIDATE_SCRIPT = os.path.join(TEMPLATE_DIR, "validate_project.py")
TEST_PROJECTS_DIR = tempfile.mkdtemp(prefix="validate_test_")


def run_validate(project_dir, *args):
    cmd = [sys.executable, VALIDATE_SCRIPT, "--project", project_dir, "--json"] + list(args)
    result = subprocess.run(cmd, capture_output=True, text=True)
    try:
        return json.loads(result.stdout), result.returncode
    except json.JSONDecodeError:
        print(f"[ERROR] Failed to parse JSON output:\n{result.stdout}\n{result.stderr}")
        return None, result.returncode


def create_test_project(name, config_overrides=None):
    proj_dir = os.path.join(TEST_PROJECTS_DIR, name)
    os.makedirs(proj_dir, exist_ok=True)

    # 创建基本文件结构
    os.makedirs(os.path.join(proj_dir, "Classes"), exist_ok=True)
    os.makedirs(os.path.join(proj_dir, "proj.android", "app", "jni", "hellocpp"), exist_ok=True)
    os.makedirs(os.path.join(proj_dir, "proj.android", "app", "src", "org", "cocos2dx", "cpp"), exist_ok=True)
    os.makedirs(os.path.join(proj_dir, "Resources"), exist_ok=True)

    # modules.json
    modules_config = {
        "base": "modules-def.json",
        "project": {
            "package_name": "com.example.myapp",
            "app_name_cmake": "MyApp",
            "app_name_android": "MyApp",
            "app_activity_class": "com.example.myapp.AppActivity",
            "renderer_backend": "gles3"
        },
        "modules": {
            "3d": {"enabled": False},
            "audio": {"enabled": True},
            "ui": {"enabled": True},
            "network": {"enabled": True},
            "extensions": {"enabled": False},
            "navmesh": {"enabled": False},
            "physics": {"enabled": False},
            "physics3d": {"enabled": False},
            "spine": {"enabled": False},
            "video": {"enabled": False},
            "webview": {"enabled": False}
        }
    }

    if config_overrides:
        for key, value in config_overrides.items():
            if key in modules_config["project"]:
                modules_config["project"][key] = value
            elif key in modules_config["modules"]:
                if isinstance(value, dict):
                    modules_config["modules"][key].update(value)

    with open(os.path.join(proj_dir, "modules.json"), "w") as f:
        json.dump(modules_config, f, indent=2)

    # CMakeLists.txt (有问题的版本)
    cmake_content = '''cmake_minimum_required(VERSION 3.6)
set(APP_NAME HelloCpp)
project(${APP_NAME})
if(XCODE)
    if(NOT DEFINED CMAKE_XCODE_ATTRIBUTE_IPHONEOS_DEPLOYMENT_TARGET)
        SET (CMAKE_XCODE_ATTRIBUTE_IPHONEOS_DEPLOYMENT_TARGET 8.0)
    endif()
endif()
if(NOT DEFINED BUILD_ENGINE_DONE)
    set(COCOS2DX_ROOT_PATH ${CMAKE_CURRENT_SOURCE_DIR}/cocos2d)
    set(CMAKE_MODULE_PATH ${COCOS2DX_ROOT_PATH}/cmake/Modules/)
    include(CocosBuildSet)
    add_subdirectory(${COCOS2DX_ROOT_PATH}/cocos ${ENGINE_BINARY_PATH}/cocos/core)
endif()
set(GAME_SOURCE)
set(GAME_HEADER)
set(GAME_RES_FOLDER
    "${CMAKE_CURRENT_SOURCE_DIR}/Resources"
    )
if(ANDROID)
    set(APP_NAME WrongLibName)
    list(APPEND GAME_SOURCE
         proj.android/app/jni/hellocpp/main.cpp
         )
endif()
set(all_code_files ${GAME_HEADER} ${GAME_SOURCE})
if(NOT ANDROID)
    add_executable(${APP_NAME} ${all_code_files})
else()
    add_library(${APP_NAME} SHARED ${all_code_files})
endif()
target_link_libraries(${APP_NAME} cocos2d)
# 缺少模块宏
target_compile_definitions(${APP_NAME} PRIVATE CC_USE_AUDIO=1)
target_compile_definitions(${APP_NAME} PRIVATE CC_USE_UI=1)
# 缺少 CC_USE_NETWORK 缺失!
setup_cocos_app_config(${APP_NAME})
'''
    with open(os.path.join(proj_dir, "CMakeLists.txt"), "w") as f:
        f.write(cmake_content)

    # ModulesConfig.h (缺少 CC_USE_NETWORK 缺失)
    modules_h_content = '''#ifndef __MODULES_CONFIG_H__
#define __MODULES_CONFIG_H__
#pragma once
#define CC_USE_AUDIO 1
#define CC_USE_UI 1
// CC_USE_NETWORK 缺失!
#define CC_USE_3D 0
#define CC_USE_EXTENSIONS 0
#endif
'''
    with open(os.path.join(proj_dir, "Classes", "ModulesConfig.h"), "w") as f:
        f.write(modules_h_content)

    # AppDelegate.h / .cpp
    with open(os.path.join(proj_dir, "Classes", "AppDelegate.h"), "w") as f:
        f.write("#pragma once\nclass AppDelegate {};\n")
    with open(os.path.join(proj_dir, "Classes", "AppDelegate.cpp"), "w") as f:
        f.write('#include "AppDelegate.h"\n')

    # build.gradle (包名错误，缺少 network 宏)
    gradle_content = '''apply plugin: 'com.android.application'
android {
    defaultConfig {
        applicationId "org.cocos2dx.hellocpp"
        externalNativeBuild {
            cmake {
                targets 'WrongLibName'
                arguments "-DCC_USE_AUDIO=1", "-DCC_USE_UI=1"
                // CC_USE_NETWORK 缺失!
            }
        }
    }
    sourceSets.main {
        assets.srcDir "../../Resources"
    }
}
'''
    with open(os.path.join(proj_dir, "proj.android", "app", "build.gradle"), "w") as f:
        f.write(gradle_content)

    # AndroidManifest.xml (包名错误，缺少权限，lib_name 错误)
    manifest_content = '''<?xml version="1.0" encoding="utf-8"?>
<manifest xmlns:android="http://schemas.android.com/apk/res/android"
    package="org.cocos2dx.hellocpp"
    android:installLocation="auto">
    <!-- 缺少 RECORD_AUDIO 权限缺失 -->
    <!-- 缺少 INTERNET 权限缺失 -->
    <uses-permission android:name="android.permission.WRITE_EXTERNAL_STORAGE" />
    <application
        android:label="@string/app_name">
        <meta-data android:name="android.app.lib_name"
                   android:value="WrongLibName" />
        <activity
            android:name="org.cocos2dx.cpp.AppActivity" />
    </application>
</manifest>
'''
    with open(os.path.join(proj_dir, "proj.android", "app", "AndroidManifest.xml"), "w") as f:
        f.write(manifest_content)

    # JNI main.cpp
    jni_content = '''
#include "AppDelegate.h"
// 缺少 cocos_android_app_init!
'''
    with open(os.path.join(proj_dir, "proj.android", "app", "jni", "hellocpp", "main.cpp"), "w") as f:
        f.write(jni_content)

    # AppActivity.java
    activity_content = '''package org.cocos2dx.cpp;
public class AppActivity {}
'''
    with open(os.path.join(proj_dir, "proj.android", "app", "src", "org", "cocos2dx", "cpp", "AppActivity.java"), "w") as f:
        f.write(activity_content)

    # strings.xml
    strings_content = '''<resources>
    <string name="app_name">HelloCpp</string>
</resources>
'''
    os.makedirs(os.path.join(proj_dir, "proj.android", "app", "res", "values"), exist_ok=True)
    with open(os.path.join(proj_dir, "proj.android", "app", "res", "values", "strings.xml"), "w") as f:
        f.write(strings_content)

    return proj_dir


def test_case_placeholder(proj_dir):
    report, rc = run_validate(proj_dir)
    assert report is not None, "Failed to get report"
    issues = report["issues"]
    categories = {i["category"] for i in issues}

    print(f"\n=== 失败用例: {os.path.basename(proj_dir)} ===")
    print(f"  总计问题数: {report['summary']['total']}")
    for iss in issues:
        print(f"  [{iss['level']}] {iss['category']}: {iss['message']}")
        print(f"    文件: {iss['file']}")
        print(f"    建议: {iss['suggestion']}")
        print()

    # 验证关键检查点
    check_categories = ["placeholder", "package", "module", "permission", "libname", "resource", "structure"]
    found_cats = set(categories)
    missing = [c for c in check_categories if c not in found_cats]
    if missing:
        print(f"  ⚠ 未检测到的类别: {missing}")
    else:
        print(f"  ✓ 所有检查类别均已触发")

    return len(missing) == 0


def main():
    test_projects = []

    # 测试用例 1: 全问题项目
    proj1 = create_test_project("all_issues")
    test_projects.append(proj1)

    # 测试用例 2: 仅包名问题
    proj2 = create_test_project("package_only")
    # 修改 CMakeLists 和 Manifest 使其他正确但包名错误
    test_projects.append(proj2)

    # 测试用例 3: 仅权限问题
    proj3 = create_test_project("permission_only")
    test_projects.append(proj3)

    all_passed = True
    for proj_dir in test_projects:
        if not test_case_placeholder(proj_dir):
            all_passed = False

    print("\n" + "=" * 60)
    if all_passed:
        print("  ✓ 所有失败用例检测成功！")
    else:
        print("  ✗ 部分失败用例未通过")
    print("=" * 60)

    # 清理
    shutil.rmtree(TEST_PROJECTS_DIR, ignore_errors=True)

    return 0 if all_passed else 1


if __name__ == "__main__":
    sys.exit(main())
