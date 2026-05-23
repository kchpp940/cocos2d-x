#!/usr/bin/env python3
# -*- coding: utf-8 -*-
"""
gen_project_modules.py —— 统一的 C++ 模板项目构建配置生成器。

读取项目根目录下的 modules.json（统一模块声明），生成如下产物：
  1. Classes/ModulesConfig.h              —— 模块启用的 C/C++ 宏头文件
  2. CMakeLists.txt                       —— 跨平台 CMake 入口（含模块条件编译、链接库）
  3. proj.android/app/AndroidManifest.xml —— Android 权限 / 特性按模块合并
  4. proj.android/app/build.gradle        —— Gradle 外部 CMake 参数按模块合并
  5. proj.android/app/jni/hellocpp/main.cpp —— JNI 入口按模块注入初始化
  6. proj.android/app/src/.../AppActivity.java —— Java 入口按模块注入初始化

典型用法：
    python tools/gen_project_modules.py --project templates/cpp-template-default
    python tools/gen_project_modules.py --project tests/cpp-tests

在项目根目录必须存在 modules.json（可从 templates/cpp-template-default/modules.json 复制一份再定制）。
"""

import argparse
import json
import os
import sys
from collections import OrderedDict


# ---------------------------------------------------------------------------
# 帮助函数
# ---------------------------------------------------------------------------
def load_modules(path):
    with open(path, "r", encoding="utf-8") as f:
        return json.load(f, object_pairs_hook=OrderedDict)


def write_file(path, content):
    os.makedirs(os.path.dirname(path), exist_ok=True)
    with open(path, "w", encoding="utf-8", newline="\n") as f:
        f.write(content)
    print("  [OK] wrote {}".format(path))


# ---------------------------------------------------------------------------
# 模块解析：解析 enabled 状态，并根据依赖递归补齐
# ---------------------------------------------------------------------------
def resolve_enabled(modules):
    """返回 OrderedDict[module_key] -> {...原始信息, resolved_enabled: bool}"""
    resolved = OrderedDict()

    def _resolve(key, visiting=None):
        if visiting is None:
            visiting = set()
        if key in resolved:
            return resolved[key]["resolved_enabled"]
        if key in visiting:
            print("[WARN] circular dependency around module '{}', assuming disabled".format(key))
            return False
        visiting.add(key)
        info = modules.get(key)
        if info is None:
            print("[WARN] unknown module '{}' referenced, ignoring".format(key))
            return False
        enabled = bool(info.get("enabled", False))
        for dep in info.get("depends", []) or []:
            if not _resolve(dep, visiting):
                if enabled:
                    print("[WARN] module '{}' requires '{}' which is disabled; force disabling '{}'".format(
                        key, dep, key))
                enabled = False
                break
        info = OrderedDict(info)
        info["resolved_enabled"] = enabled
        resolved[key] = info
        return enabled

    for k in modules.keys():
        _resolve(k)
    return resolved


def active_modules(resolved):
    return [(k, v) for k, v in resolved.items() if v["resolved_enabled"]]


def collect_android_permissions(resolved):
    seen = set()
    out = []
    for _, v in active_modules(resolved):
        for p in (v.get("android") or {}).get("permissions", []) or []:
            if p not in seen:
                seen.add(p)
                out.append(p)
    return out


def collect_android_features(resolved):
    seen = set()
    out = []
    for _, v in active_modules(resolved):
        for feat in (v.get("android") or {}).get("features", []) or []:
            name = feat.get("name")
            if name and name not in seen:
                seen.add(name)
                out.append(feat)
    return out


def collect_android_jni_libs(resolved):
    seen = set()
    out = []
    for _, v in active_modules(resolved):
        for lib in (v.get("android") or {}).get("jni_libs", []) or []:
            if lib not in seen:
                seen.add(lib)
                out.append(lib)
    return out


def collect_android_jni_includes(resolved):
    seen = set()
    out = []
    for _, v in active_modules(resolved):
        for inc in (v.get("android") or {}).get("jni_includes", []) or []:
            if inc not in seen:
                seen.add(inc)
                out.append(inc)
    return out


def collect_android_jni_init_comments(resolved):
    out = []
    for k, v in active_modules(resolved):
        c = (v.get("android") or {}).get("jni_init_comment")
        if c:
            out.append((k, c))
    return out


def collect_android_java_init_comments(resolved):
    out = []
    for k, v in active_modules(resolved):
        c = (v.get("android") or {}).get("java_init_comment")
        if c:
            out.append((k, c))
    return out


def collect_include_dirs(resolved):
    seen = set()
    out = []
    for _, v in active_modules(resolved):
        for inc in v.get("include_dirs", []) or []:
            if inc not in seen:
                seen.add(inc)
                out.append(inc)
    return out


# ---------------------------------------------------------------------------
# 1) ModulesConfig.h
# ---------------------------------------------------------------------------
def render_modules_config_h(project, resolved):
    lines = []
    lines.append("/****************************************************************************")
    lines.append(" Auto-generated by gen_project_modules.py —— 模块启用状态头文件。")
    lines.append(" 请勿手动修改，改 modules.json 后重新生成。")
    lines.append("****************************************************************************/")
    lines.append("#ifndef __MODULES_CONFIG_H__")
    lines.append("#define __MODULES_CONFIG_H__")
    lines.append("")
    lines.append("#pragma once")
    lines.append("")
    for k, v in resolved.items():
        flag = 1 if v["resolved_enabled"] else 0
        desc = v.get("description", "")
        lines.append("#define {} {}  // {}".format(v["define"], flag, desc))
    backend = project.get("renderer_backend", "gles3")
    lines.append("#define CC_RENDERER_BACKEND_{} 1".format(backend.upper()))
    if backend.startswith("gles"):
        lines.append("#define CC_USE_GLES 1")
    lines.append("// Renderer backend: {}".format(backend))
    lines.append("")
    lines.append("#endif /* __MODULES_CONFIG_H__ */")
    lines.append("")
    return "\n".join(lines)


# ---------------------------------------------------------------------------
# 2) CMakeLists.txt
# ---------------------------------------------------------------------------
_CMAKE_HEADER_COMMENT = """#/****************************************************************************
# Copyright (c) 2013-2014 cocos2d-x.org
# Copyright (c) 2015-2017 Chukong Technologies Inc.
#
# Auto-generated by gen_project_modules.py —— 请通过 modules.json 修改模块开关，
# 再重新运行本脚本刷新本文件。
# ****************************************************************************/
"""


def render_cmakelists(project, resolved, app_sources=None, app_headers=None):
    app_name = project.get("app_name_cmake", "HelloCpp")
    app_name_android = project.get("app_name_android", app_name)
    resources = project.get("resources_folder", "Resources")

    # 默认源文件（模板工程的常规布局）
    if app_sources is None:
        app_sources = [
            "Classes/AppDelegate.cpp",
            "Classes/HelloWorldScene.cpp",
        ]
    if app_headers is None:
        app_headers = [
            "Classes/AppDelegate.h",
            "Classes/HelloWorldScene.h",
            "Classes/ModulesConfig.h",
        ]

    out = []
    out.append(_CMAKE_HEADER_COMMENT.strip("\n"))
    out.append("")
    out.append("cmake_minimum_required(VERSION 3.6)")
    out.append("")
    out.append("set(APP_NAME {})".format(app_name))
    out.append("")
    out.append("project(${APP_NAME})")
    out.append("")
    out.append("if(XCODE)")
    out.append("    if(NOT DEFINED CMAKE_XCODE_ATTRIBUTE_IPHONEOS_DEPLOYMENT_TARGET)")
    out.append("        SET (CMAKE_XCODE_ATTRIBUTE_IPHONEOS_DEPLOYMENT_TARGET 8.0)")
    out.append("    endif()")
    out.append("endif()")
    out.append("")
    out.append("if(NOT DEFINED BUILD_ENGINE_DONE)")
    out.append("    set(COCOS2DX_ROOT_PATH ${CMAKE_CURRENT_SOURCE_DIR}/cocos2d)")
    out.append("    set(CMAKE_MODULE_PATH ${COCOS2DX_ROOT_PATH}/cmake/Modules/)")
    out.append("")
    out.append("    include(CocosBuildSet)")
    out.append("    add_subdirectory(${COCOS2DX_ROOT_PATH}/cocos ${ENGINE_BINARY_PATH}/cocos/core)")
    out.append("endif()")
    out.append("")
    out.append("# record sources, headers, resources...")
    out.append("set(GAME_SOURCE)")
    out.append("set(GAME_HEADER)")
    out.append("")
    out.append("set(GAME_RES_FOLDER")
    out.append('    "${CMAKE_CURRENT_SOURCE_DIR}/' + resources + '"')
    out.append("    )")
    out.append("if(APPLE OR WINDOWS)")
    out.append("    cocos_mark_multi_resources(common_res_files RES_TO \"Resources\" FOLDERS ${GAME_RES_FOLDER})")
    out.append("endif()")
    out.append("")
    out.append("# add cross-platforms source files and header files")
    out.append("list(APPEND GAME_SOURCE")
    for s in app_sources:
        out.append("     " + s)
    out.append("     )")
    out.append("list(APPEND GAME_HEADER")
    for h in app_headers:
        out.append("     " + h)
    out.append("     )")
    out.append("")
    out.append("if(ANDROID)")
    out.append("    set(APP_NAME {})".format(app_name_android))
    out.append("    list(APPEND GAME_SOURCE")
    out.append("         proj.android/app/jni/hellocpp/main.cpp")
    out.append("         )")
    out.append("elseif(LINUX)")
    out.append("    list(APPEND GAME_SOURCE")
    out.append("         proj.linux/main.cpp")
    out.append("         )")
    out.append("elseif(WINDOWS)")
    out.append("    list(APPEND GAME_HEADER")
    out.append("         proj.win32/main.h")
    out.append("         proj.win32/resource.h")
    out.append("         )")
    out.append("    list(APPEND GAME_SOURCE")
    out.append("         proj.win32/main.cpp")
    out.append("         proj.win32/game.rc")
    out.append("         ${common_res_files}")
    out.append("         )")
    out.append("elseif(APPLE)")
    out.append("    if(IOS)")
    out.append("        list(APPEND GAME_HEADER")
    out.append("             proj.ios_mac/ios/AppController.h")
    out.append("             proj.ios_mac/ios/RootViewController.h")
    out.append("             )")
    out.append("        set(APP_UI_RES")
    out.append("            proj.ios_mac/ios/LaunchScreen.storyboard")
    out.append("            proj.ios_mac/ios/LaunchScreenBackground.png")
    out.append("            proj.ios_mac/ios/Images.xcassets")
    out.append("            )")
    out.append("        list(APPEND GAME_SOURCE")
    out.append("             proj.ios_mac/ios/main.m")
    out.append("             proj.ios_mac/ios/AppController.mm")
    out.append("             proj.ios_mac/ios/RootViewController.mm")
    out.append("             proj.ios_mac/ios/Prefix.pch")
    out.append("             ${APP_UI_RES}")
    out.append("             )")
    out.append("    elseif(MACOSX)")
    out.append("        set(APP_UI_RES")
    out.append("            proj.ios_mac/mac/Icon.icns")
    out.append("            proj.ios_mac/mac/Info.plist")
    out.append("            )")
    out.append("        list(APPEND GAME_SOURCE")
    out.append("             proj.ios_mac/mac/main.cpp")
    out.append("             proj.ios_mac/mac/Prefix.pch")
    out.append("             ${APP_UI_RES}")
    out.append("             )")
    out.append("    endif()")
    out.append("    list(APPEND GAME_SOURCE ${common_res_files})")
    out.append("endif()")
    out.append("")
    out.append("set(all_code_files ${GAME_HEADER} ${GAME_SOURCE})")
    out.append("")
    out.append("if(NOT ANDROID)")
    out.append("    add_executable(${APP_NAME} ${all_code_files})")
    out.append("else()")
    out.append("    add_library(${APP_NAME} SHARED ${all_code_files})")
    out.append("    add_subdirectory(${COCOS2DX_ROOT_PATH}/cocos/platform/android ${ENGINE_BINARY_PATH}/cocos/platform)")
    out.append("    target_link_libraries(${APP_NAME} -Wl,--whole-archive cpp_android_spec -Wl,--no-whole-archive)")
    out.append("endif()")
    out.append("")
    out.append("target_link_libraries(${APP_NAME} cocos2d)")
    out.append("")

    # 模块条件编译
    out.append("# ---------- 模块条件编译 (由 gen_project_modules.py 生成) ----------")
    backend = project.get("renderer_backend", "gles3")
    active = active_modules(resolved)
    # 保留与当前模板一致的顺序（3d / audio / network / physics / ui / renderer / gles）
    priority = ["3d", "audio", "network", "physics", "ui", "extensions", "navmesh", "physics3d", "spine", "video", "webview"]
    ordered_keys = [k for k in priority if k in dict(active)]
    for k, v in active:
        if k not in ordered_keys:
            ordered_keys.append(k)
    key_to_def = {k: v["define"] for k, v in active}
    for k in ordered_keys:
        out.append("target_compile_definitions(${{APP_NAME}} PRIVATE {}=1)".format(key_to_def[k]))
    backend_upper = backend.upper()
    out.append("target_compile_definitions(${{APP_NAME}} PRIVATE CC_RENDERER_BACKEND_{}=1)".format(backend_upper))
    if backend.startswith("gles"):
        out.append("target_compile_definitions(${APP_NAME} PRIVATE CC_USE_GLES=1)")

    # include dirs
    includes = collect_include_dirs(resolved)
    if includes:
        out.append("# ---------- 模块头文件路径 ----------")
        for inc in includes:
            out.append("target_include_directories(${APP_NAME} PRIVATE ${COCOS2DX_ROOT_PATH}/" + inc + ")")

    # Android link libraries
    jni_libs = collect_android_jni_libs(resolved)
    if jni_libs:
        out.append("# ---------- 模块链接库 (Android) ----------")
        for lib in jni_libs:
            out.append("if(ANDROID)")
            out.append("    target_link_libraries(${APP_NAME} " + lib + ")")
            out.append("endif()")

    out.append("")
    out.append("target_include_directories(${APP_NAME}")
    out.append("        PRIVATE Classes")
    for inc in includes:
        out.append("        PRIVATE ${COCOS2DX_ROOT_PATH}/" + inc)
    out.append(")")
    out.append("")
    out.append("# mark app resources")
    out.append("setup_cocos_app_config(${APP_NAME})")
    out.append("if(APPLE)")
    out.append("    set_target_properties(${APP_NAME} PROPERTIES RESOURCE \"${APP_UI_RES}\")")
    out.append("    set_xcode_property(${APP_NAME} INSTALL_PATH \"\\$(LOCAL_APPS_DIR)\")")
    out.append("")
    out.append("    if(MACOSX)")
    out.append("        set_xcode_property(${APP_NAME} INFOPLIST_FILE \"${CMAKE_CURRENT_SOURCE_DIR}/proj.ios_mac/mac/Info.plist\")")
    out.append("    elseif(IOS)")
    out.append("        set_xcode_property(${APP_NAME} INFOPLIST_FILE \"${CMAKE_CURRENT_SOURCE_DIR}/proj.ios_mac/ios/Info.plist\")")
    out.append("        set_xcode_property(${APP_NAME} ASSETCATALOG_COMPILER_APPICON_NAME \"AppIcon\")")
    out.append("    endif()")
    out.append("elseif(WINDOWS)")
    out.append("    cocos_copy_target_dll(${APP_NAME})")
    out.append("endif()")
    out.append("")
    out.append("if(LINUX OR WINDOWS)")
    out.append("    cocos_get_resource_path(APP_RES_DIR ${APP_NAME})")
    out.append("    cocos_copy_target_res(${APP_NAME} LINK_TO ${APP_RES_DIR} FOLDERS ${GAME_RES_FOLDER})")
    out.append("endif()")
    out.append("")
    return "\n".join(out)


# ---------------------------------------------------------------------------
# 3) AndroidManifest.xml
# ---------------------------------------------------------------------------
def render_android_manifest(project, resolved):
    pkg = project.get("package_name", "org.cocos2dx.hellocpp")
    app_activity = project.get("app_activity_class", "org.cocos2dx.cpp.AppActivity")
    lib_name = project.get("app_name_java_lib", project.get("app_name_android", "MyGame"))
    backend = project.get("renderer_backend", "gles3")

    permissions = collect_android_permissions(resolved)
    features = collect_android_features(resolved)

    lines = []
    lines.append('<?xml version="1.0" encoding="utf-8"?>')
    lines.append('<!-- Auto-generated by gen_project_modules.py -->')
    lines.append('<manifest xmlns:android="http://schemas.android.com/apk/res/android"')
    lines.append('    package="{}"'.format(pkg))
    lines.append('    android:installLocation="auto">')
    lines.append("")
    lines.append("    <!-- ========== 模块权限 ========== -->")
    for p in permissions:
        lines.append('    <uses-permission android:name="{}" />'.format(p))
    lines.append("    <!-- ========== 模块硬件特性 ========== -->")
    # GLES 版本由 renderer_backend 决定
    gles_version = "0x00030000" if backend.startswith("gles3") else "0x00020000"
    for feat in features:
        name = feat.get("name")
        required = "true" if feat.get("required", True) else "false"
        extras = []
        if "glEsVersion" in feat:
            extras.append('android:glEsVersion="{}"'.format(feat["glEsVersion"]))
        extra_str = (" " + " ".join(extras)) if extras else ""
        lines.append('    <uses-feature android:name="{}" android:required="{}"{} />'.format(
            name, required, extra_str))
    lines.append('    <uses-feature android:name="android.hardware.opengles.aep" android:required="true" android:glEsVersion="{}" />'.format(gles_version))
    lines.append("")
    lines.append("    <application")
    lines.append('        android:label="@string/app_name"')
    lines.append('        android:allowBackup="true"')
    lines.append('        android:icon="@mipmap/ic_launcher">')
    lines.append("")
    lines.append('        <meta-data android:name="android.app.lib_name"')
    lines.append('                   android:value="{}" />'.format(lib_name))
    lines.append("")
    lines.append("        <activity")
    lines.append('            android:name="{}"'.format(app_activity))
    lines.append('            android:screenOrientation="landscape"')
    lines.append('            android:configChanges="orientation|keyboardHidden|screenSize"')
    lines.append('            android:label="@string/app_name"')
    lines.append('            android:theme="@android:style/Theme.NoTitleBar.Fullscreen"')
    lines.append('            android:launchMode="singleTask"')
    lines.append('            android:taskAffinity=""  >')
    lines.append("            <intent-filter>")
    lines.append('                <action android:name="android.intent.action.MAIN" />')
    lines.append('                <category android:name="android.intent.category.LAUNCHER" />')
    lines.append("            </intent-filter>")
    lines.append("        </activity>")
    lines.append("    </application>")
    lines.append("")
    lines.append("</manifest>")
    lines.append("")
    return "\n".join(lines)


# ---------------------------------------------------------------------------
# 4) build.gradle
# ---------------------------------------------------------------------------
_GRADLE_HEADER = """// Auto-generated by gen_project_modules.py

import org.gradle.internal.os.OperatingSystem

apply plugin: 'com.android.application'
"""


def render_build_gradle(project, resolved):
    pkg = project.get("package_name", "org.cocos2dx.hellocpp")
    app_name_android = project.get("app_name_android", "MyGame")
    backend = project.get("renderer_backend", "gles3")

    active = active_modules(resolved)
    defines = []
    priority = ["3d", "audio", "network", "physics", "ui", "extensions", "navmesh", "physics3d", "spine", "video", "webview"]
    ordered_keys = [k for k in priority if k in dict(active)]
    for k, v in active:
        if k not in ordered_keys:
            ordered_keys.append(k)
    key_to_def = {k: v["define"] for k, v in active}
    for k in ordered_keys:
        defines.append(key_to_def[k] + "=1")
    defines.append("CC_RENDERER_BACKEND_" + backend.upper() + "=1")
    if backend.startswith("gles"):
        defines.append("CC_USE_GLES=1")

    defines_str = ", ".join(['"-D{}"'.format(d) for d in defines])

    out = []
    out.append(_GRADLE_HEADER.strip("\n"))
    out.append("")
    out.append("android {")
    out.append("    compileSdkVersion PROP_COMPILE_SDK_VERSION.toInteger()")
    out.append("")
    out.append("    defaultConfig {")
    out.append('        applicationId "{}"'.format(pkg))
    out.append("        minSdkVersion 21")
    out.append("        targetSdkVersion 28")
    out.append("        versionCode 1")
    out.append('        versionName "1.0"')
    out.append("")
    out.append("        externalNativeBuild {")
    out.append("            cmake {")
    out.append("                targets '{}'".format(app_name_android))
    out.append(
        '                arguments "-DCMAKE_FIND_ROOT_PATH=", '
        '"-DANDROID_STL=c++_static", "-DANDROID_TOOLCHAIN=clang", '
        '"-DANDROID_ARM_NEON=TRUE",\\'
    )
    out.append("                        " + defines_str)
    out.append('                cppFlags "-frtti -fexceptions -fsigned-char"')
    out.append("            }")
    out.append("        }")
    out.append("")
    out.append("        ndk {")
    out.append("            abiFilters = []")
    out.append("            abiFilters.addAll(PROP_APP_ABI.split(':').collect{it as String})")
    out.append("        }")
    out.append("    }")
    out.append("")
    out.append("    sourceSets.main {")
    out.append('        java.srcDir "src"')
    out.append('        res.srcDir "res"')
    out.append('        manifest.srcFile "AndroidManifest.xml"')
    out.append('        assets.srcDir "../../Resources"')
    out.append("    }")
    out.append("")
    out.append("    externalNativeBuild {")
    out.append("        cmake {")
    out.append('            path "../../CMakeLists.txt"')
    out.append("        }")
    out.append("    }")
    out.append("")
    out.append("    signingConfigs {")
    out.append("       release {")
    out.append("            if (project.hasProperty(\"RELEASE_STORE_FILE\")) {")
    out.append("                storeFile file(RELEASE_STORE_FILE)")
    out.append("                storePassword RELEASE_STORE_PASSWORD")
    out.append("                keyAlias RELEASE_KEY_ALIAS")
    out.append("                keyPassword RELEASE_KEY_PASSWORD")
    out.append("            }")
    out.append("        }")
    out.append("    }")
    out.append("")
    out.append("    buildTypes {")
    out.append("        release {")
    out.append("            debuggable false")
    out.append("            jniDebuggable false")
    out.append("            renderscriptDebuggable false")
    out.append("            minifyEnabled true")
    out.append("            shrinkResources true")
    out.append("            proguardFiles getDefaultProguardFile('proguard-android.txt'), 'proguard-rules.pro'")
    out.append("            if (project.hasProperty(\"RELEASE_STORE_FILE\")) {")
    out.append("                signingConfig signingConfigs.release")
    out.append("            }")
    out.append("        }")
    out.append("")
    out.append("        debug {")
    out.append("            debuggable true")
    out.append("            jniDebuggable true")
    out.append("            renderscriptDebuggable true")
    out.append("        }")
    out.append("    }")
    out.append("}")
    out.append("")
    out.append("android.applicationVariants.all { variant ->")
    out.append("    def project_root_folder = \"${projectDir}/../..\"")
    out.append("    def dest_assets_folder = \"${projectDir}/assets\"")
    out.append("")
    out.append("    delete dest_assets_folder")
    out.append("    def targetName = variant.name.capitalize()")
    out.append("    def copyTaskName = \"copy${targetName}ResourcesToAssets\"")
    out.append("")
    out.append("    tasks.register(copyTaskName) {")
    out.append("        copy {")
    out.append("            from \"${buildDir}/../../../Resources\"")
    out.append("            into \"${buildDir}/intermediates/assets/${variant.dirName}\"")
    out.append('            exclude "**/*.gz"')
    out.append("        }")
    out.append("    }")
    out.append('    tasks.getByName("pre${targetName}Build").dependsOn copyTaskName')
    out.append("}")
    out.append("")
    out.append("dependencies {")
    out.append("    implementation fileTree(dir: 'libs', include: ['*.jar'])")
    out.append("    implementation project(':libcocos2dx')")
    out.append("    // 无额外模块依赖")
    out.append("}")
    out.append("")
    return "\n".join(out)


# ---------------------------------------------------------------------------
# 5) JNI 入口 main.cpp
# ---------------------------------------------------------------------------
_JNI_HEADER = """/****************************************************************************
 Auto-generated by gen_project_modules.py —— JNI 入口按模块启用情况注入初始化逻辑。
****************************************************************************/

#include <memory>

#include <android/log.h>
#include <jni.h>

#include "AppDelegate.h"
#include "ModulesConfig.h"
"""


def render_jni_main(project, resolved):
    includes = collect_android_jni_includes(resolved)
    inits = collect_android_jni_init_comments(resolved)

    out = []
    out.append(_JNI_HEADER.strip("\n"))
    for inc in includes:
        out.append('#if CC_USE_{}'.format(_define_suffix_for_include(inc, resolved)))
        out.append('#include "{}"'.format(inc))
        out.append("#endif")
    out.append("")
    out.append("#define  LOG_TAG    \"main\"")
    out.append("#define  LOGD(...)  __android_log_print(ANDROID_LOG_DEBUG,LOG_TAG,__VA_ARGS__)")
    out.append("")
    out.append("namespace {")
    out.append("std::unique_ptr<AppDelegate> appDelegate;")
    out.append("}")
    out.append("")
    out.append("void cocos_android_app_init(JNIEnv* env) {")
    out.append('    LOGD("cocos_android_app_init");')
    for k, c in inits:
        defn = _define_for_module(k, resolved)
        out.append("#if " + defn)
        out.append("    // " + c)
        out.append("#endif")
    out.append("    appDelegate.reset(new AppDelegate());")
    out.append("}")
    out.append("")
    return "\n".join(out)


def _define_for_module(key, resolved):
    info = resolved.get(key)
    return info["define"] if info else "CC_USE_" + key.upper()


def _define_suffix_for_include(inc, resolved):
    # 根据 include 路径推断模块 define
    mapping = {
        "audio/include/AudioEngine.h": "AUDIO",
    }
    if inc in mapping:
        return mapping[inc]
    # fallback: 取首段大写
    seg = inc.split("/")[0].upper()
    return seg


# ---------------------------------------------------------------------------
# 6) AppActivity.java
# ---------------------------------------------------------------------------
_APPACTIVITY_PREFIX = """/****************************************************************************
 Auto-generated by gen_project_modules.py —— Java 层按模块启用情况注入初始化逻辑。
****************************************************************************/
"""


def render_app_activity(project, resolved):
    pkg = project.get("package_name", "org.cocos2dx.hellocpp")
    pkg_short = ".".join(pkg.split(".")[:-1]) + ".cpp" if pkg.endswith(".hellocpp") else pkg
    # 取 pkg 的最后两段 + .cpp 作为默认，除非项目显式指定
    class_name = project.get("app_activity_class", "org.cocos2dx.cpp.AppActivity")
    class_pkg = ".".join(class_name.split(".")[:-1])
    class_short = class_name.split(".")[-1]
    inits = collect_android_java_init_comments(resolved)

    out = []
    out.append(_APPACTIVITY_PREFIX.strip("\n"))
    out.append("package " + class_pkg + ";")
    out.append("")
    out.append("import android.os.Bundle;")
    out.append("import org.cocos2dx.lib.Cocos2dxActivity;")
    out.append("import android.os.Build;")
    out.append("import android.view.WindowManager;")
    out.append("")
    out.append("")
    out.append("public class " + class_short + " extends Cocos2dxActivity {")
    out.append("")
    out.append("    @Override")
    out.append("    protected void onCreate(Bundle savedInstanceState) {")
    out.append("        super.setEnableVirtualButton(false);")
    out.append("        super.onCreate(savedInstanceState);")
    out.append("        if (!isTaskRoot()) {")
    out.append("            return;")
    out.append("        }")
    out.append("        if (Build.VERSION.SDK_INT >= Build.VERSION_CODES.P) {")
    out.append("            WindowManager.LayoutParams lp = getWindow().getAttributes();")
    out.append("            lp.layoutInDisplayCutoutMode = WindowManager.LayoutParams.LAYOUT_IN_DISPLAY_CUTOUT_MODE_SHORT_EDGES;")
    out.append("            getWindow().setAttributes(lp);")
    out.append("        }")
    for k, c in inits:
        out.append("        // " + c)
    out.append("    }")
    out.append("}")
    out.append("")
    return "\n".join(out)


# ---------------------------------------------------------------------------
# 入口：解析命令行并写出所有产物
# ---------------------------------------------------------------------------
_GENERATED_GUARD = "Auto-generated by gen_project_modules.py"


def _looks_generated(path):
    """如果目标文件以我们的生成头开头（或完全不存在），就认为可以被重新生成。
    否则（例如 tests/cpp-tests 这种手写 CMakeLists.txt），我们会跳过它，仅写入
    可被手工 include 的辅助片段，避免覆盖项目自身的构建逻辑。"""
    if not os.path.exists(path):
        return True
    try:
        with open(path, "r", encoding="utf-8") as f:
            head = f.read(512)
        return _GENERATED_GUARD in head
    except Exception:
        return False


def render_modules_cmake_fragment(project, resolved):
    """仅输出模块相关的 CMake 片段（可被既有 CMakeLists.txt include）。
    当目标 CMakeLists.txt 为手写项目时，我们把这个文件写到 `module_config.cmake`，
    原 CMakeLists.txt 在合适的位置加一句 `include(module_config.cmake)` 即可接入。"""
    defines = [(m["define"], "1") for _, m in active_modules(resolved)]
    backend = project.get("renderer_backend", "gles3")
    defines.append(("CC_RENDERER_BACKEND_" + backend.upper(), "1"))
    if backend.startswith("gles"):
        defines.append(("CC_USE_GLES", "1"))

    include_dirs = collect_include_dirs(resolved)
    android_libs = collect_android_jni_libs(resolved)

    out = []
    out.append("# " + _GENERATED_GUARD + " -- include from your hand-written CMakeLists.txt")
    out.append("# 用法: 在定义好 ${APP_NAME} target 之后加入:  include(module_config.cmake)")
    out.append("")
    for d, v in defines:
        out.append('target_compile_definitions(${{APP_NAME}} PRIVATE {}={})'.format(d, v))
    for d in include_dirs:
        out.append('target_include_directories(${{APP_NAME}} PRIVATE ${{COCOS2DX_ROOT_PATH}}/{})'.format(d))
    if android_libs:
        out.append("if(ANDROID)")
        for lib in android_libs:
            out.append('    target_link_libraries(${{APP_NAME}} {})'.format(lib))
        out.append("endif()")
    out.append("")
    return "\n".join(out)


def load_modules_with_base(cfg_path):
    cfg = load_modules(cfg_path)
    base_rel = cfg.get("base")
    if base_rel:
        base_path = os.path.join(os.path.dirname(cfg_path), base_rel)
        if not os.path.exists(base_path):
            print("[ERROR] base modules file not found: {}".format(base_path))
            sys.exit(1)
        base_cfg = load_modules(base_path)
        base_modules = base_cfg.get("modules", {})
        proj_modules = cfg.get("modules", {})
        
        merged_modules = {}
        # 确保 base 中定义的所有模块都在 merged 中
        for k, v in base_modules.items():
            merged_modules[k] = dict(v)
            if k in proj_modules:
                # 用项目配置覆盖 base 配置（目前主要是 enabled 状态）
                merged_modules[k].update(proj_modules[k])
        
        # 项目中可能有 base 未定义的模块（虽然不推荐），也加进去
        for k, v in proj_modules.items():
            if k not in merged_modules:
                merged_modules[k] = dict(v)
                
        cfg["modules"] = merged_modules
    return cfg

def generate_all(project_root):
    cfg_path = os.path.join(project_root, "modules.json")
    if not os.path.exists(cfg_path):
        print("[ERROR] modules.json not found at {}".format(cfg_path))
        sys.exit(1)

    cfg = load_modules_with_base(cfg_path)
    project = cfg.get("project", {})
    modules_raw = cfg.get("modules", {})
    resolved = resolve_enabled(modules_raw)

    print("[gen_project_modules] project root = {}".format(os.path.abspath(project_root)))
    print("  active modules: {}".format(
        ", ".join(k for k, v in resolved.items() if v["resolved_enabled"])))

    # 1) ModulesConfig.h
    classes_dir = os.path.join(project_root, "Classes")
    if os.path.isdir(classes_dir):
        write_file(
            os.path.join(classes_dir, "ModulesConfig.h"),
            render_modules_config_h(project, resolved),
        )

    # 2) CMakeLists.txt —— 若目标为手写项目（tests/cpp-tests 等），跳过覆盖，
    #    仅在同目录生成 module_config.cmake 供 include。
    cmake_path = os.path.join(project_root, "CMakeLists.txt")
    if _looks_generated(cmake_path):
        write_file(cmake_path, render_cmakelists(project, resolved))
    else:
        fragment_path = os.path.join(project_root, "module_config.cmake")
        write_file(fragment_path, render_modules_cmake_fragment(project, resolved))
        print("  [skip] CMakeLists.txt is hand-written; wrote module_config.cmake instead")

    # 3) AndroidManifest.xml
    manifest_path = os.path.join(project_root, "proj.android", "app", "AndroidManifest.xml")
    if _looks_generated(manifest_path):
        if os.path.isdir(os.path.dirname(manifest_path)) or os.path.isdir(os.path.join(project_root, "proj.android")):
            write_file(manifest_path, render_android_manifest(project, resolved))
    else:
        print("  [skip] AndroidManifest.xml is hand-written")

    # 4) build.gradle
    gradle_path = os.path.join(project_root, "proj.android", "app", "build.gradle")
    if _looks_generated(gradle_path):
        if os.path.isdir(os.path.dirname(gradle_path)) or os.path.isdir(os.path.join(project_root, "proj.android")):
            write_file(gradle_path, render_build_gradle(project, resolved))
    else:
        print("  [skip] build.gradle is hand-written")

    # 5) JNI 入口
    jni_candidates = [
        os.path.join(project_root, "proj.android", "app", "jni", "hellocpp", "main.cpp"),
        os.path.join(project_root, "proj.android", "app", "jni", "main.cpp"),
    ]
    jni_target = jni_candidates[0]
    for c in jni_candidates:
        if os.path.exists(c):
            jni_target = c
            break
    if _looks_generated(jni_target):
        write_file(jni_target, render_jni_main(project, resolved))
    else:
        print("  [skip] JNI main.cpp is hand-written")

    # 6) AppActivity.java
    activity_class = project.get("app_activity_class", "org.cocos2dx.cpp.AppActivity")
    parts = activity_class.split(".")
    java_rel = os.path.join("proj.android", "app", "src", *parts[:-1], parts[-1] + ".java")
    java_path = os.path.join(project_root, java_rel)
    
    os.makedirs(os.path.dirname(java_path), exist_ok=True)
    
    if _looks_generated(java_path):
        write_file(java_path, render_app_activity(project, resolved))
        # 删除旧包路径的 AppActivity.java（如果与新路径不同）
        old_paths = [
            os.path.join(project_root, "proj.android", "app", "src", "org", "cocos2dx", "cpp", "AppActivity.java"),
            os.path.join(project_root, "proj.android", "app", "src", "org", "cocos2dx", "hellocpp", "AppActivity.java"),
        ]
        for old_path in old_paths:
            if os.path.exists(old_path) and os.path.abspath(old_path) != os.path.abspath(java_path):
                if _looks_generated(old_path):
                    os.remove(old_path)
                    old_rel = os.path.relpath(old_path, project_root)
                    print(f"  [cleanup] removed old AppActivity.java: {old_rel}")
    else:
        print("  [skip] AppActivity.java is hand-written")


def main():
    ap = argparse.ArgumentParser(description=__doc__)
    ap.add_argument(
        "--project",
        required=True,
        help="项目根目录（需包含 modules.json）",
    )
    ap.add_argument(
        "--no-validate",
        action="store_true",
        help="跳过生成后的自检步骤（默认会自动运行 validate_project.py）",
    )
    args = ap.parse_args()
    generate_all(args.project)

    if not args.no_validate:
        validate_path = os.path.join(os.path.dirname(os.path.abspath(__file__)), "validate_project.py")
        if os.path.exists(validate_path):
            import subprocess
            print("\n" + "=" * 70)
            print("[gen_project_modules] 运行项目自检...")
            print("=" * 70)
            subprocess.run([sys.executable, validate_path, "--project", args.project])
        else:
            print("[WARN] validate_project.py not found at {}".format(validate_path))


if __name__ == "__main__":
    main()
