#!/usr/bin/env python3
# -*- coding: utf-8 -*-
"""
validate_project.py —— 模板工程生成后的自检流程（深度一致性闭环检查）。

对已生成的 cocos2d-x 项目执行一致性检查：
  1. 模板占位符残留检测
  2. 包名一致性检查 (build.gradle / AndroidManifest / AppActivity)
  3. 模块宏三方一致性 (ModulesConfig.h / CMakeLists.txt / build.gradle)
  4. Manifest 权限完整性 (按 modules.json 启用模块，含多余权限检测)
  5. JNI lib_name 一致性 (CMakeLists / build.gradle / AndroidManifest 三方)
  6. 资源目录与 build.gradle assets.srcDir 一致性
  7. CMakeLists.txt 结构完整性

用法：
    python tools/validate_project.py --project path/to/project
    python tools/validate_project.py --project path/to/project --fix         # 尝试自动修复
    python tools/validate_project.py --project path/to/project --json        # JSON 格式输出
    python tools/validate_project.py --project path/to/project --deep        # 深度检查（含多余项检测）
"""

import argparse
import json
import os
import re
import sys
from collections import OrderedDict
from typing import Any, Dict, List, Optional, Set, Tuple


# ---------------------------------------------------------------------------
# 常量：模板默认占位符（项目创建后不应残留）
# ---------------------------------------------------------------------------
TEMPLATE_PLACEHOLDERS: Dict[str, Dict] = {
    "HelloCpp": {
        "type": "project_name",
        "files": [
            "CMakeLists.txt",
            "proj.android/app/res/values/strings.xml",
        ],
        "suggestion": "应替换为实际项目名",
    },
    "MyGame": {
        "type": "android_lib_name",
        "files": [
            "CMakeLists.txt",
            "proj.android/app/build.gradle",
            "proj.android/app/AndroidManifest.xml",
        ],
        "suggestion": "应与 modules.json 中 app_name_android 保持一致",
    },
    "org.cocos2dx.hellocpp": {
        "type": "package_name",
        "files": [
            "proj.android/app/build.gradle",
            "proj.android/app/AndroidManifest.xml",
        ],
        "suggestion": "应替换为实际包名（如 com.example.myapp）",
    },
    "org.cocos2dx.cpp": {
        "type": "java_package",
        "files": [
            "proj.android/app/src/org/cocos2dx/cpp/AppActivity.java",
            "proj.android/app/AndroidManifest.xml",
        ],
        "suggestion": "应随包名迁移到新路径",
    },
}

# 允许残留占位符的文件
ALLOWED_FILES: Set[str] = {"gen_project_modules.py", "validate_project.py", "modules-def.json"}


# ---------------------------------------------------------------------------
# 帮助函数
# ---------------------------------------------------------------------------
def read_file_safe(path: str) -> Optional[str]:
    try:
        with open(path, "r", encoding="utf-8") as f:
            return f.read()
    except Exception:
        return None


def find_project_root(start: str) -> Optional[str]:
    cur = os.path.abspath(start)
    for _ in range(10):
        if os.path.isfile(os.path.join(cur, "modules.json")):
            return cur
        if os.path.isfile(os.path.join(cur, "CMakeLists.txt")):
            return cur
        parent = os.path.dirname(cur)
        if parent == cur:
            break
        cur = parent
    return None


def load_modules_json(project_root: str) -> Dict:
    cfg_path = os.path.join(project_root, "modules.json")
    if not os.path.exists(cfg_path):
        return {}
    try:
        with open(cfg_path, "r", encoding="utf-8") as f:
            return json.load(f, object_pairs_hook=OrderedDict)
    except Exception:
        return {}


def resolve_enabled_modules(modules_cfg: Dict) -> OrderedDict:
    if not modules_cfg:
        return OrderedDict()
    modules_raw = modules_cfg.get("modules", {})
    resolved: OrderedDict = OrderedDict()

    def _resolve(key: str, visiting: Optional[Set[str]] = None) -> bool:
        if visiting is None:
            visiting = set()
        if key in resolved:
            return resolved[key]["resolved_enabled"]
        if key in visiting:
            return False
        visiting.add(key)
        info = modules_raw.get(key)
        if info is None:
            return False
        enabled = bool(info.get("enabled", False))
        for dep in info.get("depends", []) or []:
            if not _resolve(dep, visiting):
                if enabled:
                    enabled = False
                break
        info = OrderedDict(info)
        info["resolved_enabled"] = enabled
        resolved[key] = info
        return enabled

    for k in modules_raw.keys():
        _resolve(k)
    return resolved


# ---------------------------------------------------------------------------
# Issue 类
# ---------------------------------------------------------------------------
class Issue:
    def __init__(self, level: str, category: str, message: str,
                 file_path: str = "", line: int = 0, suggestion: str = ""):
        self.level = level          # error / warning / info
        self.category = category    # placeholder / package / module / permission / structure / libname / resource
        self.message = message
        self.file_path = file_path
        self.line = line
        self.suggestion = suggestion

    def to_dict(self) -> Dict:
        return OrderedDict([
            ("level", self.level),
            ("category", self.category),
            ("message", self.message),
            ("file", self.file_path),
            ("line", self.line),
            ("suggestion", self.suggestion),
        ])

    def __str__(self) -> str:
        prefix = {"error": "✗", "warning": "⚠", "info": "ℹ"}.get(self.level, "?")
        loc = ""
        if self.file_path:
            loc = f"  [{self.file_path}"
            if self.line:
                loc += f":{self.line}"
            loc += "]"
        return f"  {prefix} {self.category}: {self.message}{loc}\n    → {self.suggestion}"


# ---------------------------------------------------------------------------
# 主收集函数
# ---------------------------------------------------------------------------
def collect_issues(project_root: str, deep: bool = False) -> List[Issue]:
    issues: List[Issue] = []
    cfg = load_modules_json(project_root)
    project_cfg = cfg.get("project", {}) if cfg else {}
    resolved = resolve_enabled_modules(cfg)

    expected_pkg = project_cfg.get("package_name", "")
    expected_app_name = project_cfg.get("app_name_cmake", "")
    expected_app_name_android = project_cfg.get("app_name_android", expected_app_name)
    expected_activity = project_cfg.get("app_activity_class", "")

    # 1) 占位符残留
    issues.extend(check_placeholders(project_root, project_cfg))

    # 2) 包名一致性
    issues.extend(check_package_consistency(project_root, expected_pkg, expected_activity))

    # 3) 模块宏三方一致性
    issues.extend(check_module_macros(project_root, resolved, deep))

    # 4) Manifest 权限
    issues.extend(check_manifest_permissions(project_root, resolved, deep))

    # 5) JNI lib_name 一致性
    issues.extend(check_lib_name_consistency(project_root, expected_app_name_android))

    # 6) 资源目录 & assets.srcDir 一致性
    issues.extend(check_resource_consistency(project_root))

    # 7) CMakeLists 结构完整性
    issues.extend(check_cmakelists_structure(project_root))

    return issues


# ===========================================================================
# 1) 占位符残留检测
# ===========================================================================
def check_placeholders(project_root: str, project_cfg: Dict) -> List[Issue]:
    issues: List[Issue] = []
    expected_pkg = project_cfg.get("package_name", "")
    expected_app_name = project_cfg.get("app_name_cmake", "")
    expected_app_name_android = project_cfg.get("app_name_android", expected_app_name)

    reported: Set[Tuple[str, str]] = set()

    for ph, info in TEMPLATE_PLACEHOLDERS.items():
        for rel_path in info["files"]:
            full_path = os.path.join(project_root, rel_path)
            if not os.path.exists(full_path):
                continue
            content = read_file_safe(full_path) or ""

            if info["type"] == "package_name" and expected_pkg and expected_pkg != ph:
                if ph in content and (rel_path, ph) not in reported:
                    reported.add((rel_path, ph))
                    issues.append(Issue(
                        level="error",
                        category="placeholder",
                        message=f"模板包名 '{ph}' 残留",
                        file_path=rel_path,
                        suggestion=f"应替换为项目实际包名 '{expected_pkg}'。",
                    ))
            elif info["type"] == "project_name" and expected_app_name and expected_app_name != ph:
                if ph in content and (rel_path, ph) not in reported:
                    reported.add((rel_path, ph))
                    issues.append(Issue(
                        level="error",
                        category="placeholder",
                        message=f"模板项目名 '{ph}' 残留",
                        file_path=rel_path,
                        suggestion=f"应替换为项目实际名称 '{expected_app_name}'。",
                    ))
            elif info["type"] == "android_lib_name" and expected_app_name_android and expected_app_name_android != ph:
                if ph in content and (rel_path, ph) not in reported:
                    reported.add((rel_path, ph))
                    issues.append(Issue(
                        level="error",
                        category="placeholder",
                        message=f"Android 库名 '{ph}' 残留",
                        file_path=rel_path,
                        suggestion=f"应与 modules.json 中 app_name_android='{expected_app_name_android}' 保持一致。",
                    ))
            elif info["type"] == "java_package":
                if ph in content and expected_pkg and expected_pkg != "org.cocos2dx.hellocpp" and (rel_path, ph) not in reported:
                    reported.add((rel_path, ph))
                    expected_java_pkg = ".".join(expected_pkg.split(".")[:-1]) + ".cpp"
                    issues.append(Issue(
                        level="warning",
                        category="placeholder",
                        message=f"模板 Java 包路径 '{ph}' 残留",
                        file_path=rel_path,
                        suggestion=f"AppActivity.java 应迁移到 '{expected_java_pkg}' 包路径。",
                    ))

    return issues


# ===========================================================================
# 2) 包名一致性检查（三方对比）
# ===========================================================================
def check_package_consistency(project_root: str, expected_pkg: str, expected_activity: str) -> List[Issue]:
    issues: List[Issue] = []

    gradle_path = os.path.join(project_root, "proj.android", "app", "build.gradle")
    manifest_path = os.path.join(project_root, "proj.android", "app", "AndroidManifest.xml")

    gradle_pkg = ""
    manifest_pkg = ""
    manifest_activity = ""

    if os.path.exists(gradle_path):
        content = read_file_safe(gradle_path) or ""
        m = re.search(r'applicationId\s+"([^"]+)"', content)
        if m:
            gradle_pkg = m.group(1)

    if os.path.exists(manifest_path):
        content = read_file_safe(manifest_path) or ""
        m = re.search(r'package="([^"]+)"', content)
        if m:
            manifest_pkg = m.group(1)
        m = re.search(r'android:name="([^"]+\.AppActivity)"', content)
        if m:
            manifest_activity = m.group(1)

    # Gradle vs Manifest 包名必须一致
    if gradle_pkg and manifest_pkg and gradle_pkg != manifest_pkg:
        issues.append(Issue(
            level="error",
            category="package",
            message=f"包名不一致: build.gradle='{gradle_pkg}' vs AndroidManifest='{manifest_pkg}'",
            file_path="proj.android/app/build.gradle & proj.android/app/AndroidManifest.xml",
            suggestion="两个文件的包名必须一致。建议统一为 modules.json 中 project.package_name 的值。",
        ))

    # 与 modules.json 期望值对比
    if expected_pkg:
        if gradle_pkg and gradle_pkg != expected_pkg:
            issues.append(Issue(
                level="error",
                category="package",
                message=f"build.gradle 包名 '{gradle_pkg}' 与 modules.json 期望 '{expected_pkg}' 不一致",
                file_path="proj.android/app/build.gradle",
                suggestion=f"修改 build.gradle 中的 applicationId 为 '{expected_pkg}'，或更新 modules.json。",
            ))
        if manifest_pkg and manifest_pkg != expected_pkg:
            issues.append(Issue(
                level="error",
                category="package",
                message=f"AndroidManifest 包名 '{manifest_pkg}' 与 modules.json 期望 '{expected_pkg}' 不一致",
                file_path="proj.android/app/AndroidManifest.xml",
                suggestion=f"修改 AndroidManifest.xml 中的 package 属性为 '{expected_pkg}'。",
            ))

    # AppActivity 路径检查
    if expected_activity:
        expected_java_rel = os.path.join("proj.android", "app", "src",
                                          *expected_activity.split(".")[:-1],
                                          expected_activity.split(".")[-1] + ".java")
        expected_java_full = os.path.join(project_root, expected_java_rel)
        if not os.path.exists(expected_java_full):
            issues.append(Issue(
                level="error",
                category="package",
                message=f"AppActivity.java 不在期望路径: {expected_java_rel}",
                file_path=expected_java_rel,
                suggestion=f"确认 AppActivity.java 是否已迁移到新包路径。当前 manifest 引用: {manifest_activity}",
            ))
        else:
            # 检查文件内部 package 声明
            activity_content = read_file_safe(expected_java_full) or ""
            expected_class_pkg = ".".join(expected_activity.split(".")[:-1])
            pkg_match = re.search(r'^package\s+([^;]+);', activity_content, re.MULTILINE)
            if pkg_match and pkg_match.group(1) != expected_class_pkg:
                issues.append(Issue(
                    level="error",
                    category="package",
                    message=f"AppActivity.java 内部 package '{pkg_match.group(1)}' 与期望 '{expected_class_pkg}' 不一致",
                    file_path=expected_java_rel,
                    suggestion=f"修改 AppActivity.java 中的 package 声明为 '{expected_class_pkg}'。",
                ))

    # Manifest 中 activity name 与包名匹配
    if manifest_activity and manifest_pkg:
        if not manifest_activity.startswith(manifest_pkg):
            issues.append(Issue(
                level="error",
                category="package",
                message=f"Activity 类名 '{manifest_activity}' 与包名 '{manifest_pkg}' 不匹配",
                file_path="proj.android/app/AndroidManifest.xml",
                suggestion=f"Activity 应位于 '{manifest_pkg}' 包或其子包下。",
            ))

    return issues


# ===========================================================================
# 3) 模块宏三方一致性检查
# ===========================================================================
def check_module_macros(project_root: str, resolved: OrderedDict, deep: bool = False) -> List[Issue]:
    issues: List[Issue] = []
    if not resolved:
        return issues

    modules_cfg_path = os.path.join(project_root, "Classes", "ModulesConfig.h")
    cmake_path = os.path.join(project_root, "CMakeLists.txt")
    gradle_path = os.path.join(project_root, "proj.android", "app", "build.gradle")

    # 从 ModulesConfig.h 提取
    header_defines: Dict[str, int] = {}
    if os.path.exists(modules_cfg_path):
        content = read_file_safe(modules_cfg_path) or ""
        # 匹配 CC_USE_* 和 CC_RENDERER_BACKEND_* 宏
        for m in re.finditer(r'#define\s+(CC_(?:USE_|RENDERER_BACKEND_)\w+)\s+(\d+)', content):
            header_defines[m.group(1)] = int(m.group(2))

    # 从 CMakeLists.txt 提取
    cmake_defines: Dict[str, int] = {}
    if os.path.exists(cmake_path):
        content = read_file_safe(cmake_path) or ""
        for m in re.finditer(r'target_compile_definitions.*PRIVATE\s+(CC_(?:USE_|RENDERER_BACKEND_)\w+)=(\d+)', content):
            cmake_defines[m.group(1)] = int(m.group(2))

    # 从 build.gradle 提取
    gradle_defines: Dict[str, int] = {}
    if os.path.exists(gradle_path):
        content = read_file_safe(gradle_path) or ""
        for m in re.finditer(r'-D(CC_(?:USE_|RENDERER_BACKEND_)\w+)=(\d+)', content):
            gradle_defines[m.group(1)] = int(m.group(2))

    # 期望的宏集合
    expected_defines: Dict[str, int] = {}
    for _, info in resolved.items():
        define_name = info.get("define", "")
        if define_name:
            expected_defines[define_name] = 1 if info.get("resolved_enabled") else 0

    # 添加 renderer backend 相关宏
    backend = (load_modules_json(project_root).get("project") or {}).get("renderer_backend", "gles3")
    expected_defines[f"CC_RENDERER_BACKEND_{backend.upper()}"] = 1
    if backend.startswith("gles"):
        expected_defines["CC_USE_GLES"] = 1

    # 检查 ModulesConfig.h
    for def_name, expected_val in expected_defines.items():
        if def_name in header_defines:
            if header_defines[def_name] != expected_val:
                issues.append(Issue(
                    level="error",
                    category="module",
                    message=f"ModulesConfig.h 中 {def_name}={header_defines[def_name]}，期望 {expected_val}",
                    file_path="Classes/ModulesConfig.h",
                    suggestion="运行 python tools/gen_project_modules.py --project . 重新生成。",
                ))
        else:
            issues.append(Issue(
                level="warning",
                category="module",
                message=f"ModulesConfig.h 缺少宏 {def_name} (期望 {expected_val})",
                file_path="Classes/ModulesConfig.h",
                suggestion="运行 python tools/gen_project_modules.py --project . 重新生成。",
            ))

    # 深度检查：ModulesConfig.h 中多余的宏
    if deep:
        for def_name, val in header_defines.items():
            if def_name not in expected_defines and def_name not in expected_defines:
                issues.append(Issue(
                    level="warning",
                    category="module",
                    message=f"ModulesConfig.h 中存在未在 modules.json 中定义的宏 {def_name}={val}",
                    file_path="Classes/ModulesConfig.h",
                    suggestion=f"如果 {def_name} 不再需要，从 ModulesConfig.h 中移除。",
                ))

    # 检查 CMakeLists.txt
    for def_name, expected_val in expected_defines.items():
        if expected_val == 1 and def_name not in cmake_defines:
            issues.append(Issue(
                level="warning",
                category="module",
                message=f"CMakeLists.txt 缺少启用的模块宏 {def_name}",
                file_path="CMakeLists.txt",
                suggestion="运行 python tools/gen_project_modules.py --project . 重新生成。",
            ))

    # 检查 build.gradle
    for def_name, expected_val in expected_defines.items():
        if expected_val == 1 and def_name not in gradle_defines:
            issues.append(Issue(
                level="warning",
                category="module",
                message=f"build.gradle cmake 参数缺少启用的模块宏 {def_name}",
                file_path="proj.android/app/build.gradle",
                suggestion="运行 python tools/gen_project_modules.py --project . 重新生成。",
            ))

    # 三方一致性检查：已启用模块的宏在三个文件中是否都存在
    active_defines = [d for d, v in expected_defines.items() if v == 1]
    for d in active_defines:
        in_header = d in header_defines and header_defines[d] == 1
        in_cmake = d in cmake_defines and cmake_defines[d] == 1
        in_gradle = d in gradle_defines and gradle_defines[d] == 1
        if not (in_header and in_cmake and in_gradle):
            where = []
            if not in_header:
                where.append("ModulesConfig.h")
            if not in_cmake:
                where.append("CMakeLists.txt")
            if not in_gradle:
                where.append("build.gradle")
            issues.append(Issue(
                level="error",
                category="module",
                message=f"模块宏 {d} 三方不一致 (缺失: {', '.join(where)})",
                file_path=" & ".join(where),
                suggestion="运行 python tools/gen_project_modules.py --project . 重新生成所有产物。",
            ))

    return issues


# ===========================================================================
# 4) Manifest 权限完整性检查
# ===========================================================================
def check_manifest_permissions(project_root: str, resolved: OrderedDict, deep: bool = False) -> List[Issue]:
    issues: List[Issue] = []
    if not resolved:
        return issues

    manifest_path = os.path.join(project_root, "proj.android", "app", "AndroidManifest.xml")
    if not os.path.exists(manifest_path):
        issues.append(Issue(
            level="error",
            category="permission",
            message="AndroidManifest.xml 不存在",
            file_path="proj.android/app/AndroidManifest.xml",
            suggestion="确认 proj.android/app/AndroidManifest.xml 路径正确，或运行 gen_project_modules.py 生成。",
        ))
        return issues

    content = read_file_safe(manifest_path) or ""

    # 收集已启用模块需要的权限和特性
    required_permissions: List[str] = []
    required_features: List[Dict] = []
    for _, info in resolved.items():
        if not info.get("resolved_enabled"):
            continue
        android_cfg = info.get("android") or {}
        for perm in android_cfg.get("permissions", []) or []:
            if perm not in required_permissions:
                required_permissions.append(perm)
        for feat in android_cfg.get("features", []) or []:
            if not any(f.get("name") == feat.get("name") for f in required_features):
                required_features.append(feat)

    # 检查必需的权限是否存在
    for perm in required_permissions:
        if f'android:name="{perm}"' not in content:
            enabled_modules = [
                k for k, v in resolved.items()
                if v.get("resolved_enabled") and perm in (v.get("android") or {}).get("permissions", [])
            ]
            issues.append(Issue(
                level="error",
                category="permission",
                message=f"缺少必需权限: {perm}",
                file_path="proj.android/app/AndroidManifest.xml",
                suggestion=f"模块 {', '.join(enabled_modules)} 需要此权限。添加: <uses-permission android:name=\"{perm}\" />",
            ))

    # 深度检查：多余的权限
    if deep:
        manifest_perms = re.findall(r'<uses-permission[^>]*android:name="([^"]+)"', content)
        all_known_perms = set()
        for _, info in resolved.items():
            for p in (info.get("android") or {}).get("permissions", []) or []:
                all_known_perms.add(p)
        # 基础必需权限（不检查）
        base_perms = {"android.permission.INTERNET"}
        for perm in manifest_perms:
            if perm not in all_known_perms and perm not in base_perms:
                # 检查是否有任何已禁用模块需要它
                needed_by_disabled = False
                for _, info in resolved.items():
                    if not info.get("resolved_enabled") and perm in (info.get("android") or {}).get("permissions", []):
                        needed_by_disabled = True
                        break
                if needed_by_disabled:
                    issues.append(Issue(
                        level="warning",
                        category="permission",
                        message=f"多余权限: {perm} (仅被已禁用模块需要)",
                        file_path="proj.android/app/AndroidManifest.xml",
                        suggestion=f"如果不需要此权限，可移除。如果稍后启用相关模块则保留。",
                    ))

    # 检查硬件特性
    for feat in required_features:
        feat_name = feat.get("name", "")
        if feat_name and f'android:name="{feat_name}"' not in content:
            enabled_modules = [
                k for k, v in resolved.items()
                if v.get("resolved_enabled") and any(
                    f.get("name") == feat_name for f in (v.get("android") or {}).get("features", [])
                )
            ]
            issues.append(Issue(
                level="warning",
                category="permission",
                message=f"缺少硬件特性: {feat_name}",
                file_path="proj.android/app/AndroidManifest.xml",
                suggestion=f"模块 {', '.join(enabled_modules)} 需要此特性。",
            ))

    # 检查 GLES 版本声明
    backend = (load_modules_json(project_root).get("project") or {}).get("renderer_backend", "gles3")
    expected_gles = "0x00030000" if backend.startswith("gles3") else "0x00020000"
    if expected_gles not in content:
        issues.append(Issue(
            level="error",
            category="permission",
            message=f"GLES 版本声明应为 {expected_gles} (当前 renderer_backend={backend})",
            file_path="proj.android/app/AndroidManifest.xml",
            suggestion="修改 android:glEsVersion 属性，或更新 modules.json 中 renderer_backend。",
        ))

    # 检查 lib_name meta-data
    lib_name_match = re.search(r'<meta-data[^>]*android:name="android\.app\.lib_name"[^>]*android:value="([^"]+)"', content)
    if not lib_name_match:
        issues.append(Issue(
            level="error",
            category="permission",
            message="缺少 android.app.lib_name meta-data",
            file_path="proj.android/app/AndroidManifest.xml",
            suggestion="添加 <meta-data android:name=\"android.app.lib_name\" android:value=\"MyGame\" />",
        ))

    return issues


# ===========================================================================
# 5) JNI lib_name 一致性检查
# ===========================================================================
def check_lib_name_consistency(project_root: str, expected_lib_name: str) -> List[Issue]:
    issues: List[Issue] = []

    cmake_path = os.path.join(project_root, "CMakeLists.txt")
    gradle_path = os.path.join(project_root, "proj.android", "app", "build.gradle")
    manifest_path = os.path.join(project_root, "proj.android", "app", "AndroidManifest.xml")

    cmake_lib_name = ""
    gradle_lib_name = ""
    manifest_lib_name = ""

    # 从 CMakeLists.txt 提取 ANDROID 分支的 APP_NAME
    if os.path.exists(cmake_path):
        content = read_file_safe(cmake_path) or ""
        m = re.search(r'if\s*\(\s*ANDROID\s*\)\s*\n\s*set\s*\(\s*APP_NAME\s+"?([^"\)\s]+)"?', content, re.MULTILINE)
        if m:
            cmake_lib_name = m.group(1).strip('"')

    # 从 build.gradle 提取 targets
    if os.path.exists(gradle_path):
        content = read_file_safe(gradle_path) or ""
        m = re.search(r"targets\s+'([^']+)'", content)
        if m:
            gradle_lib_name = m.group(1)

    # 从 AndroidManifest.xml 提取 lib_name
    if os.path.exists(manifest_path):
        content = read_file_safe(manifest_path) or ""
        m = re.search(r'android:name="android\.app\.lib_name"[^>]*android:value="([^"]+)"', content)
        if m:
            manifest_lib_name = m.group(1)

    # 三方对比
    all_names = {"CMakeLists.txt": cmake_lib_name, "build.gradle": gradle_lib_name, "AndroidManifest.xml": manifest_lib_name}
    non_empty = {k: v for k, v in all_names.items() if v}

    if len(non_empty) >= 2:
        values = set(non_empty.values())
        if len(values) > 1:
            issues.append(Issue(
                level="error",
                category="libname",
                message=f"JNI lib_name 不一致: {', '.join(f'{k}={v}' for k, v in non_empty.items())}",
                file_path=" & ".join(non_empty.keys()),
                suggestion="三个文件中的 lib_name 必须一致。建议统一为 modules.json 中 app_name_android 的值。",
            ))

    # 与 modules.json 期望值对比
    if expected_lib_name:
        for src, name in non_empty.items():
            if name != expected_lib_name:
                file_map = {
                    "CMakeLists.txt": "CMakeLists.txt",
                    "build.gradle": "proj.android/app/build.gradle",
                    "AndroidManifest.xml": "proj.android/app/AndroidManifest.xml",
                }
                issues.append(Issue(
                    level="error",
                    category="libname",
                    message=f"{src} lib_name '{name}' 与 modules.json 期望 '{expected_lib_name}' 不一致",
                    file_path=file_map.get(src, src),
                    suggestion=f"修改 {src} 中的 lib_name 为 '{expected_lib_name}'。",
                ))

    return issues


# ===========================================================================
# 6) 资源目录与 build.gradle assets.srcDir 一致性
# ===========================================================================
def check_resource_consistency(project_root: str) -> List[Issue]:
    issues: List[Issue] = []

    res_dir = os.path.join(project_root, "Resources")
    gradle_path = os.path.join(project_root, "proj.android", "app", "build.gradle")

    # 检查 Resources 目录
    if not os.path.isdir(res_dir):
        issues.append(Issue(
            level="error",
            category="resource",
            message="Resources/ 目录不存在",
            file_path="Resources/",
            suggestion="创建 Resources 目录并放入游戏资源（图片、音频、配置等）。",
        ))
    else:
        entries = [e for e in os.listdir(res_dir) if e != ".gitkeep"]
        if not entries:
            issues.append(Issue(
                level="info",
                category="resource",
                message="Resources/ 目录为空",
                file_path="Resources/",
                suggestion="建议添加至少一个测试资源以验证资源加载。",
            ))

    # 检查 build.gradle 中的 assets.srcDir 配置
    if os.path.exists(gradle_path):
        content = read_file_safe(gradle_path) or ""
        assets_match = re.search(r'assets\.srcDir\s+"([^"]+)"', content)
        if assets_match:
            assets_path = assets_match.group(1)
            # assets.srcDir 通常是相对路径，如 "../../Resources"
            full_assets_path = os.path.normpath(os.path.join(
                os.path.dirname(gradle_path), assets_path))
            if not os.path.isdir(full_assets_path):
                issues.append(Issue(
                    level="error",
                    category="resource",
                    message=f"build.gradle assets.srcDir 指向不存在的目录: '{assets_path}'",
                    file_path="proj.android/app/build.gradle",
                    suggestion=f"确认 assets.srcDir 路径正确。当前解析为: {full_assets_path}",
                ))
            elif full_assets_path != os.path.normpath(res_dir):
                issues.append(Issue(
                    level="warning",
                    category="resource",
                    message=f"assets.srcDir '{assets_path}' 与项目 Resources/ 目录不一致",
                    file_path="proj.android/app/build.gradle",
                    suggestion="assets.srcDir 应指向项目根目录下的 Resources/ 目录。",
                ))

    # 检查 CMakeLists.txt 中的资源目录
    cmake_path = os.path.join(project_root, "CMakeLists.txt")
    if os.path.exists(cmake_path):
        content = read_file_safe(cmake_path) or ""
        res_match = re.search(r'GAME_RES_FOLDER\s*\n\s*"([^"]+)"', content)
        if res_match:
            cmake_res = res_match.group(1)
            if cmake_res != "${CMAKE_CURRENT_SOURCE_DIR}/Resources":
                issues.append(Issue(
                    level="warning",
                    category="resource",
                    message=f"CMakeLists.txt 资源目录 '{cmake_res}' 不是标准的 Resources/",
                    file_path="CMakeLists.txt",
                    suggestion="GAME_RES_FOLDER 应指向 ${CMAKE_CURRENT_SOURCE_DIR}/Resources。",
                ))

    return issues


# ===========================================================================
# 7) CMakeLists 结构完整性
# ===========================================================================
def check_cmakelists_structure(project_root: str) -> List[Issue]:
    issues: List[Issue] = []

    cmake_path = os.path.join(project_root, "CMakeLists.txt")
    if not os.path.exists(cmake_path):
        issues.append(Issue(
            level="error",
            category="structure",
            message="CMakeLists.txt 不存在",
            file_path="CMakeLists.txt",
            suggestion="运行 gen_project_modules.py 生成，或从模板复制。",
        ))
        return issues

    content = read_file_safe(cmake_path) or ""

    # 检查必需的 CMake 结构
    required_patterns = [
        (r"cmake_minimum_required\s*\(", "cmake_minimum_required 缺失"),
        (r"project\s*\(\s*\$\{?APP_NAME\}?\s*\)", "project() 声明缺失"),
        (r"add_(executable|library)\s*\(\s*\$\{?APP_NAME\}?", "add_executable/add_library 缺失"),
        (r"target_link_libraries\s*\(\s*\$\{?APP_NAME\}?\s+cocos2d", "target_link_libraries(cocos2d) 缺失"),
        (r"setup_cocos_app_config\s*\(", "setup_cocos_app_config() 缺失"),
    ]

    for pattern, msg in required_patterns:
        if not re.search(pattern, content):
            issues.append(Issue(
                level="warning",
                category="structure",
                message=f"CMakeLists.txt 缺少必要结构: {msg}",
                file_path="CMakeLists.txt",
                suggestion="参考模板 CMakeLists.txt 补全缺失结构，或重新运行 gen_project_modules.py。",
            ))

    # 检查 Classes 目录
    classes_dir = os.path.join(project_root, "Classes")
    if os.path.isdir(classes_dir):
        for required in ["AppDelegate.h", "AppDelegate.cpp"]:
            p = os.path.join(classes_dir, required)
            if not os.path.exists(p):
                issues.append(Issue(
                    level="warning",
                    category="structure",
                    message=f"缺少文件 Classes/{required}",
                    file_path=f"Classes/{required}",
                    suggestion="从模板复制或创建该文件。",
                ))
    else:
        issues.append(Issue(
            level="error",
            category="structure",
            message="Classes/ 目录不存在",
            file_path="Classes/",
            suggestion="创建 Classes 目录并添加 AppDelegate.h / AppDelegate.cpp。",
        ))

    # 检查 JNI 入口
    jni_candidates = [
        os.path.join(project_root, "proj.android", "app", "jni", "hellocpp", "main.cpp"),
        os.path.join(project_root, "proj.android", "app", "jni", "main.cpp"),
    ]
    jni_found = any(os.path.exists(c) for c in jni_candidates)
    if not jni_found:
        issues.append(Issue(
            level="error",
            category="structure",
            message="JNI 入口 main.cpp 未找到",
            file_path="proj.android/app/jni/hellocpp/main.cpp",
            suggestion="运行 gen_project_modules.py 生成，或手动创建 JNI 入口文件。",
        ))
    else:
        # 检查 JNI 入口是否引用了正确的模块头文件
        for jni_path in jni_candidates:
            if os.path.exists(jni_path):
                jni_content = read_file_safe(jni_path) or ""
                if '#include "AppDelegate.h"' not in jni_content:
                    issues.append(Issue(
                        level="warning",
                        category="structure",
                        message="JNI 入口缺少 #include \"AppDelegate.h\"",
                        file_path=os.path.relpath(jni_path, project_root),
                        suggestion="JNI 入口必须包含 AppDelegate.h 以创建应用实例。",
                    ))
                if 'cocos_android_app_init' not in jni_content:
                    issues.append(Issue(
                        level="error",
                        category="structure",
                        message="JNI 入口缺少 cocos_android_app_init 函数",
                        file_path=os.path.relpath(jni_path, project_root),
                        suggestion="JNI 入口必须定义 cocos_android_app_init 函数来初始化应用。",
                    ))
                break

    return issues


# ===========================================================================
# 输出格式化
# ===========================================================================
def print_report(issues: List[Issue], project_root: str) -> bool:
    errors = [i for i in issues if i.level == "error"]
    warnings = [i for i in issues if i.level == "warning"]
    infos = [i for i in issues if i.level == "info"]

    print("=" * 70)
    print(f"  项目自检报告: {project_root}")
    print("=" * 70)
    print(f"  总计: {len(issues)} 项问题  "
          f"(错误 {len(errors)} / 警告 {len(warnings)} / 提示 {len(infos)})")
    print("-" * 70)

    if not issues:
        print("\n  ✓ 所有检查通过！项目配置一致。")
        return True

    categories: Dict[str, List[Issue]] = {}
    for iss in issues:
        categories.setdefault(iss.category, []).append(iss)

    cat_names = {
        "placeholder": "模板占位符残留",
        "package": "包名一致性",
        "module": "模块宏匹配",
        "permission": "Manifest 权限",
        "libname": "JNI lib_name 一致性",
        "resource": "资源目录一致性",
        "structure": "项目结构",
    }

    for cat_key in ["placeholder", "package", "module", "permission", "libname", "resource", "structure"]:
        cat_issues = categories.get(cat_key, [])
        if not cat_issues:
            continue
        print(f"\n  ▶ {cat_names.get(cat_key, cat_key)} ({len(cat_issues)} 项)")
        for iss in cat_issues:
            print(str(iss))

    print()
    print("=" * 70)
    if errors:
        print("  ✗ 存在严重问题，请先修复错误再继续开发。")
    elif warnings:
        print("  ⚠ 存在警告项，建议修复以保证构建一致性。")
    else:
        print("  ℹ 仅有提示信息。")
    print("=" * 70)

    return len(errors) == 0


def print_json_report(issues: List[Issue], project_root: str):
    report = OrderedDict([
        ("project_root", project_root),
        ("summary", OrderedDict([
            ("total", len(issues)),
            ("errors", sum(1 for i in issues if i.level == "error")),
            ("warnings", sum(1 for i in issues if i.level == "warning")),
            ("infos", sum(1 for i in issues if i.level == "info")),
        ])),
        ("issues", [iss.to_dict() for iss in issues]),
    ])
    print(json.dumps(report, indent=2, ensure_ascii=False))


# ===========================================================================
# 自动修复
# ===========================================================================
def try_auto_fix(project_root: str, issues: List[Issue]) -> List[Issue]:
    remaining: List[Issue] = []
    cfg = load_modules_json(project_root)
    expected_pkg = (cfg.get("project") or {}).get("package_name", "")
    expected_app_name = (cfg.get("project") or {}).get("app_name_cmake", "")
    expected_app_name_android = (cfg.get("project") or {}).get("app_name_android", expected_app_name)

    for iss in issues:
        fixed = False
        fpath = os.path.join(project_root, iss.file_path) if iss.file_path else ""

        # 修复包名占位符
        if iss.category == "placeholder" and expected_pkg and os.path.exists(fpath):
            content = read_file_safe(fpath)
            if content and "org.cocos2dx.hellocpp" in content:
                new_content = content.replace("org.cocos2dx.hellocpp", expected_pkg)
                with open(fpath, "w", encoding="utf-8") as f:
                    f.write(new_content)
                print(f"  [FIX] 替换包名占位符: {iss.file_path}")
                fixed = True

        # 修复项目名占位符
        if iss.category == "placeholder" and expected_app_name and os.path.exists(fpath):
            content = read_file_safe(fpath)
            if content and "HelloCpp" in content and iss.level == "error":
                new_content = content.replace("HelloCpp", expected_app_name)
                with open(fpath, "w", encoding="utf-8") as f:
                    f.write(new_content)
                print(f"  [FIX] 替换项目名占位符: {iss.file_path}")
                fixed = True

        # 修复 Android 库名占位符
        if iss.category == "placeholder" and expected_app_name_android and os.path.exists(fpath):
            content = read_file_safe(fpath)
            if content and "MyGame" in content and iss.level == "error":
                new_content = content.replace("MyGame", expected_app_name_android)
                with open(fpath, "w", encoding="utf-8") as f:
                    f.write(new_content)
                print(f"  [FIX] 替换库名占位符: {iss.file_path}")
                fixed = True

        # 提示需要重新生成的问题
        if iss.category in ("module", "permission", "libname") and not fixed:
            print(f"  [HINT] {iss.category} 问题需重新生成: python tools/gen_project_modules.py --project .")

        if not fixed:
            remaining.append(iss)

    return remaining


# ===========================================================================
# 入口
# ===========================================================================
def main():
    ap = argparse.ArgumentParser(description=__doc__)
    ap.add_argument("--project", required=True, help="项目根目录")
    ap.add_argument("--fix", action="store_true", help="尝试自动修复可修复的问题")
    ap.add_argument("--json", action="store_true", help="JSON 格式输出")
    ap.add_argument("--deep", action="store_true", help="深度检查（含多余项检测）")
    args = ap.parse_args()

    project_root = os.path.abspath(args.project)
    if not os.path.isdir(project_root):
        print(f"[ERROR] 目录不存在: {project_root}")
        sys.exit(2)

    # 自动定位项目根
    if not os.path.exists(os.path.join(project_root, "modules.json")) and \
       not os.path.exists(os.path.join(project_root, "CMakeLists.txt")):
        found = find_project_root(project_root)
        if found:
            print(f"[INFO] 自动定位项目根目录: {found}")
            project_root = found

    issues = collect_issues(project_root, deep=args.deep)

    if args.fix:
        print("=== 尝试自动修复 ===")
        issues = try_auto_fix(project_root, issues)
        issues = collect_issues(project_root, deep=args.deep)

    if args.json:
        print_json_report(issues, project_root)
    else:
        ok = print_report(issues, project_root)
        if not ok:
            sys.exit(1)


if __name__ == "__main__":
    main()
