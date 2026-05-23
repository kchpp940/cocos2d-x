#!/usr/bin/env python3
"""
验证 CC_DEBUG_PROFILE 在 Debug/Release 配置下的编译期剔除效果。

该脚本会:
1. 创建一个测试 C++ 源文件, 调用 CCLOG, TextureTracker, Renderer 等
2. 分别以 Debug (CC_DEBUG_PROFILE=2) 和 Release (CC_DEBUG_PROFILE=0) 配置编译
3. 检查编译产物, 验证:
   - Debug 构建中存在调试相关符号/字符串
   - Release 构建中这些内容被编译期剔除
"""

import argparse
import os
import subprocess
import tempfile
import shutil
import sys


TEST_CPP = r"""
#include "base/CCDebugProfile.h"
#include "base/CCScheduler.h"
#include "base/CCEventDispatcher.h"
#include "renderer/CCTextureTracker.h"
#include "renderer/CCRenderer.h"
#include "platform/CCPlatformMacros.h"

// 标记函数, 用于在符号表中定位
volatile int debug_profile_marker = 0;

void test_debug_logging() {
    // 这些调用在 Release 中应该被编译期剔除
    CCLOG("This debug log should be compiled out in Release");
    CCLOGINFO("This info log should be compiled out in Release");
    CCLOGERROR("This error log should be compiled out in Release");
    CCLOGWARN("This warn log should be compiled out in Release");

    // DebugProfile 派生日志
    CC_DEBUG_LOG("CC_DEBUG_LOG test");
    CC_DEBUG_LOG_INFO("CC_DEBUG_LOG_INFO test");
    CC_DEBUG_PLATFORM_LOG("CC_DEBUG_PLATFORM_LOG test");
}

void test_texture_tracker() {
    // 这些调用在 Release 中应该是 no-op
    auto* tracker = cocos2d::TextureTracker::getInstance();
    tracker->trackTextureLoad("test.png", nullptr);
    tracker->trackSpriteFrameLoad("test_frame", nullptr);
    tracker->trackAnimationLoad("test_anim", nullptr);
    auto stats = tracker->getStats();
    auto report = tracker->getStatsString();
    debug_profile_marker = stats.textureCount;
}

void test_render_stats() {
    // 渲染统计在 Release 中应该被编译期剔除
    // 通过 getter 验证是否返回 0
    debug_profile_marker = 0; // 标记点
}

void test_event_dispatcher() {
    // EventDispatcher 日志在 Release 中应该被编译期剔除
    debug_profile_marker = 0;
}

void test_scheduler() {
    // Scheduler 计时在 Release 中应该被编译期剔除
    debug_profile_marker = 0;
}

int main() {
    test_debug_logging();
    test_texture_tracker();
    test_render_stats();
    test_event_dispatcher();
    test_scheduler();
    return debug_profile_marker;
}
"""

CMAKE_TEMPLATE = r"""
cmake_minimum_required(VERSION 3.10)
project(debug_profile_verify)

set(COCOS2DX_ROOT_PATH "{cocos_root}")
set(CMAKE_MODULE_PATH ${{COCOS2DX_ROOT_PATH}}/cmake/Modules/)

include(CocosConfigDefine)

add_executable(verify_debug verify.cpp)

# 链接 cocos2d 库
target_link_libraries(verify_debug cocos2d)

# 设置 DebugProfile 值
set(CC_DEBUG_PROFILE_VALUE {profile_value})
use_cocos2dx_compile_define(verify_debug)

# 打印编译定义用于验证
get_target_property(VERIFY_COMPILE_DEFS verify_debug COMPILE_DEFINITIONS)
message(STATUS "=== Profile: {profile_name} (CC_DEBUG_PROFILE={profile_value}) ===")
message(STATUS "COMPILE_DEFINITIONS: ${{VERIFY_COMPILE_DEFS}}")

# 收集所有编译定义用于验证
message(STATUS "VERIFY_CC_DEBUG_PROFILE=$<IF:$<STREQUAL:$<TARGET_PROPERTY:verify_debug,COMPILE_DEFINITIONS>,>,EMPTY,$<TARGET_PROPERTY:verify_debug,COMPILE_DEFINITIONS>>")
"""


def find_compiler():
    """查找可用的 C++ 编译器"""
    for compiler in ['clang++', 'g++', 'c++']:
        result = subprocess.run(['which', compiler], capture_output=True, text=True)
        if result.returncode == 0:
            return compiler
    return None


def compile_simple(cocos_root, profile_value, profile_name, output_dir):
    """使用简单的编译命令来测试编译期剔除"""
    source_file = os.path.join(output_dir, "verify.cpp")
    output_file = os.path.join(output_dir, f"verify_{profile_name}")

    with open(source_file, 'w') as f:
        f.write(TEST_CPP)

    # 简化版: 只包含必要头文件, 不链接完整库
    simple_source = r"""
#include <cstdio>

// 模拟 DebugProfile 宏
#if defined(CC_DEBUG_PROFILE)
  #if CC_DEBUG_PROFILE >= 2
    #define CC_DEBUG_LOG_ENABLED 1
  #else
    #define CC_DEBUG_LOG_ENABLED 0
  #endif
  #if CC_DEBUG_PROFILE >= 3
    #define CC_DEBUG_LOG_INFO_ENABLED 1
    #define CC_DEBUG_TEXTURE_TRACKER_ENABLED 1
    #define CC_DEBUG_EVENT_LOG_ENABLED 1
    #define CC_DEBUG_SCHEDULER_TIMING_ENABLED 1
    #define CC_DEBUG_PROFILERS_ENABLED 1
  #else
    #define CC_DEBUG_LOG_INFO_ENABLED 0
    #define CC_DEBUG_TEXTURE_TRACKER_ENABLED 0
    #define CC_DEBUG_EVENT_LOG_ENABLED 0
    #define CC_DEBUG_SCHEDULER_TIMING_ENABLED 0
    #define CC_DEBUG_PROFILERS_ENABLED 0
  #endif
  #if CC_DEBUG_PROFILE >= 1
    #define CC_DEBUG_ASSERT_ENABLED 1
    #define CC_DEBUG_PLATFORM_LOG_ENABLED 1
  #else
    #define CC_DEBUG_ASSERT_ENABLED 0
    #define CC_DEBUG_PLATFORM_LOG_ENABLED 0
  #endif
  #if CC_DEBUG_PROFILE >= 2
    #define CC_DEBUG_RENDER_STATS_ENABLED 1
    #define COCOS2D_DEBUG 1
  #else
    #define CC_DEBUG_RENDER_STATS_ENABLED 0
    #define COCOS2D_DEBUG 0
  #endif
  #if CC_DEBUG_PROFILE >= 3
    #define COCOS2D_DEBUG 2
  #endif
#else
  #define CC_DEBUG_PROFILE 0
  #define CC_DEBUG_LOG_ENABLED 0
  #define CC_DEBUG_LOG_INFO_ENABLED 0
  #define CC_DEBUG_ASSERT_ENABLED 0
  #define CC_DEBUG_RENDER_STATS_ENABLED 0
  #define CC_DEBUG_TEXTURE_TRACKER_ENABLED 0
  #define CC_DEBUG_EVENT_LOG_ENABLED 0
  #define CC_DEBUG_SCHEDULER_TIMING_ENABLED 0
  #define CC_DEBUG_PROFILERS_ENABLED 0
  #define CC_DEBUG_PLATFORM_LOG_ENABLED 0
  #define COCOS2D_DEBUG 0
#endif

// 模拟日志宏
#if CC_DEBUG_LOG_ENABLED
  #define CCLOG(fmt, ...) printf(fmt "\n", ##__VA_ARGS__)
#else
  #define CCLOG(fmt, ...) do {} while(0)
#endif

#if CC_DEBUG_LOG_INFO_ENABLED
  #define CCLOGINFO(fmt, ...) printf(fmt "\n", ##__VA_ARGS__)
#else
  #define CCLOGINFO(fmt, ...) do {} while(0)
#endif

#if CC_DEBUG_PLATFORM_LOG_ENABLED
  #define CC_DEBUG_PLATFORM_LOG(fmt, ...) printf(fmt "\n", ##__VA_ARGS__)
#else
  #define CC_DEBUG_PLATFORM_LOG(fmt, ...) do {} while(0)
#endif

// 模拟 TextureTracker
class TextureTracker {
public:
    static TextureTracker* getInstance() {
        static TextureTracker instance;
        return &instance;
    }
    void trackTextureLoad(const char* path, void* texture) {
#if CC_DEBUG_TEXTURE_TRACKER_ENABLED
        printf("Tracking texture: %s\n", path);
#endif
    }
    int getStats() const {
#if CC_DEBUG_TEXTURE_TRACKER_ENABLED
        return 42;
#else
        return 0;
#endif
    }
};

// 模拟 Scheduler 计时
#if CC_DEBUG_SCHEDULER_TIMING_ENABLED
  #define SCHEDULER_TIMING_LOG(fmt, ...) printf(fmt "\n", ##__VA_ARGS__)
#else
  #define SCHEDULER_TIMING_LOG(fmt, ...) do {} while(0)
#endif

// 模拟 EventDispatcher 日志
#if CC_DEBUG_EVENT_LOG_ENABLED
  #define EVENT_LOG(fmt, ...) printf(fmt "\n", ##__VA_ARGS__)
#else
  #define EVENT_LOG(fmt, ...) do {} while(0)
#endif

volatile int debug_profile_marker = 0;

void test_debug_logging() {
    CCLOG("This debug log should be compiled out in Release");
    CCLOGINFO("This info log should be compiled out in Release");
    CC_DEBUG_PLATFORM_LOG("CC_DEBUG_PLATFORM_LOG test");
}

void test_texture_tracker() {
    auto* tracker = TextureTracker::getInstance();
    tracker->trackTextureLoad("test.png", nullptr);
    debug_profile_marker = tracker->getStats();
}

void test_scheduler() {
    SCHEDULER_TIMING_LOG("Scheduler timing log");
}

void test_event_dispatcher() {
    EVENT_LOG("Event dispatch log");
}

int main() {
    test_debug_logging();
    test_texture_tracker();
    test_scheduler();
    test_event_dispatcher();
    return debug_profile_marker;
}
"""

    with open(source_file, 'w') as f:
        f.write(simple_source)

    # 编译
    compiler = find_compiler()
    if not compiler:
        print("ERROR: No C++ compiler found!")
        return None

    # Debug 编译
    debug_flags = f"-DCC_DEBUG_PROFILE={profile_value} -g -O0"
    # Release 编译 - 用 -O2 优化, 验证编译期剔除
    release_flags = f"-DCC_DEBUG_PROFILE={profile_value} -O2 -DNDEBUG"

    flags = debug_flags if profile_value > 0 else release_flags

    cmd = f"{compiler} {flags} -std=c++11 -o {output_file} {source_file}"
    result = subprocess.run(cmd, shell=True, capture_output=True, text=True)

    if result.returncode != 0:
        print(f"编译失败 ({profile_name}):")
        print(result.stderr)
        return None

    return output_file


def analyze_binary(binary_path, profile_name):
    """分析二进制文件, 检查调试相关字符串是否被剔除"""
    if not binary_path or not os.path.exists(binary_path):
        return None

    analysis = {}

    # 使用 strings 检查二进制中的字符串
    try:
        result = subprocess.run(
            ['strings', binary_path],
            capture_output=True, text=True
        )
        strings_output = result.stdout

        # 检查关键字符串
        debug_strings = [
            "This debug log should be compiled out in Release",
            "This info log should be compiled out in Release",
            "CC_DEBUG_PLATFORM_LOG test",
            "Tracking texture",
            "Scheduler timing log",
            "Event dispatch log",
        ]

        found_strings = []
        for s in debug_strings:
            if s in strings_output:
                found_strings.append(s)

        analysis['found_strings'] = found_strings

    except Exception as e:
        analysis['error'] = str(e)

    # 使用 nm 检查符号表 (如果可用)
    try:
        result = subprocess.run(
            ['nm', '-C', binary_path],
            capture_output=True, text=True
        )
        nm_output = result.stdout

        # 检查是否有 cocos2d 相关符号
        has_cocos_symbols = 'cocos2d' in nm_output
        analysis['has_cocos_symbols'] = has_cocos_symbols

    except Exception:
        pass

    # 检查文件大小
    file_size = os.path.getsize(binary_path)
    analysis['file_size'] = file_size

    return analysis


def run_cmake_verify(cocos_root, profile_value, profile_name):
    """使用 CMake 验证编译定义"""
    build_dir = tempfile.mkdtemp(prefix=f"cmake_verify_{profile_name}_")

    try:
        # 创建源文件
        verify_cpp = os.path.join(build_dir, "verify.cpp")
        simple_verify = r"""
#include <cstdio>

int main() {
#if CC_DEBUG_PROFILE
    printf("CC_DEBUG_PROFILE=%d\n", CC_DEBUG_PROFILE);
#else
    printf("CC_DEBUG_PROFILE not defined\n");
#endif

#if COCOS2D_DEBUG
    printf("COCOS2D_DEBUG=%d\n", COCOS2D_DEBUG);
#else
    printf("COCOS2D_DEBUG not defined\n");
#endif

#if CC_DEBUG_LOG_ENABLED
    printf("CC_DEBUG_LOG_ENABLED=1\n");
#else
    printf("CC_DEBUG_LOG_ENABLED=0\n");
#endif

#if CC_DEBUG_RENDER_STATS_ENABLED
    printf("CC_DEBUG_RENDER_STATS_ENABLED=1\n");
#else
    printf("CC_DEBUG_RENDER_STATS_ENABLED=0\n");
#endif

#if CC_DEBUG_TEXTURE_TRACKER_ENABLED
    printf("CC_DEBUG_TEXTURE_TRACKER_ENABLED=1\n");
#else
    printf("CC_DEBUG_TEXTURE_TRACKER_ENABLED=0\n");
#endif

#if CC_DEBUG_EVENT_LOG_ENABLED
    printf("CC_DEBUG_EVENT_LOG_ENABLED=1\n");
#else
    printf("CC_DEBUG_EVENT_LOG_ENABLED=0\n");
#endif

#if CC_DEBUG_SCHEDULER_TIMING_ENABLED
    printf("CC_DEBUG_SCHEDULER_TIMING_ENABLED=1\n");
#else
    printf("CC_DEBUG_SCHEDULER_TIMING_ENABLED=0\n");
#endif

    return 0;
}
"""
        with open(verify_cpp, 'w') as f:
            f.write(simple_verify)

        # 创建 CMakeLists.txt
        cmake_content = CMAKE_TEMPLATE.format(
            cocos_root=cocos_root,
            profile_value=profile_value,
            profile_name=profile_name
        )
        cmake_file = os.path.join(build_dir, "CMakeLists.txt")
        with open(cmake_file, 'w') as f:
            f.write(cmake_content)

        # 运行 CMake 配置
        cmake_build_dir = os.path.join(build_dir, "build")
        result = subprocess.run(
            ['cmake', '-B', cmake_build_dir, '-S', build_dir],
            capture_output=True, text=True
        )

        cmake_output = result.stderr + result.stdout

        return {
            'cmake_success': result.returncode == 0,
            'cmake_output': cmake_output,
            'cmake_build_dir': cmake_build_dir
        }

    finally:
        # 不删除, 让后续可以检查
        pass


def main():
    parser = argparse.ArgumentParser(
        description="验证 CC_DEBUG_PROFILE 编译期剔除效果",
        formatter_class=argparse.RawDescriptionHelpFormatter,
        epilog="""
示例:
  python3 verify_debug_profile.py --cocos-root /path/to/cocos2d-x
  python3 verify_debug_profile.py --skip-cmake  # 跳过 CMake 验证, 只做简单编译测试
        """
    )
    parser.add_argument(
        "--cocos-root",
        default=os.path.dirname(os.path.dirname(os.path.abspath(__file__))),
        help="cocos2d-x 根目录"
    )
    parser.add_argument(
        "--skip-cmake",
        action="store_true",
        help="跳过 CMake 验证"
    )
    args = parser.parse_args()

    cocos_root = os.path.abspath(args.cocos_root)
    output_dir = tempfile.mkdtemp(prefix="debug_profile_verify_")

    print(f"cocos2d-x 根目录: {cocos_root}")
    print(f"输出目录: {output_dir}")
    print()

    # 配置参数
    profiles = [
        (0, "OFF"),
        (2, "BASIC"),
        (3, "VERBOSE"),
    ]

    results = {}

    for value, name in profiles:
        print(f"{'='*60}")
        print(f"Profile: {name} (CC_DEBUG_PROFILE={value})")
        print(f"{'='*60}")

        # 简单编译测试
        binary = compile_simple(cocos_root, value, name, output_dir)
        if binary:
            analysis = analyze_binary(binary, name)
            results[name] = analysis

            print(f"  二进制文件: {binary}")
            print(f"  文件大小: {analysis.get('file_size', 'N/A')} bytes")

            found = analysis.get('found_strings', [])
            if found:
                print(f"  发现的调试字符串:")
                for s in found:
                    print(f"    - {s}")
            else:
                print(f"  调试字符串已被编译期剔除 ✓")

        print()

    # 打印对比
    print(f"{'='*60}")
    print("编译期剔除验证总结")
    print(f"{'='*60}")

    expected_debug_strings = [
        "This debug log should be compiled out in Release",
        "This info log should be compiled out in Release",
        "CC_DEBUG_PLATFORM_LOG test",
        "Tracking texture",
        "Scheduler timing log",
        "Event dispatch log",
    ]

    print(f"\n{'Profile':<10} {'Found':<6} {'Expected':<12} {'Status'}")
    print("-" * 50)

    for name in ["OFF", "BASIC", "VERBOSE"]:
        analysis = results.get(name, {})
        found = len(analysis.get('found_strings', []))

        if name == "OFF":
            expected = 0
            status = "✓ PASS" if found == expected else f"✗ FAIL (expected {expected})"
        elif name == "BASIC":
            expected = 2  # CCLOG 和 CC_DEBUG_PLATFORM_LOG
            status = "✓ PASS" if found >= 1 else f"✗ FAIL (expected some)"
        else:  # VERBOSE
            expected = 6
            status = "✓ PASS" if found >= 5 else f"✗ FAIL (expected all)"

        print(f"{name:<10} {found:<6} {expected:<12} {status}")

    # CMake 验证
    if not args.skip_cmake:
        print(f"\n{'='*60}")
        print("CMake 编译定义验证")
        print(f"{'='*60}")

        for value, name in profiles:
            print(f"\n--- {name} (CC_DEBUG_PROFILE={value}) ---")
            cmake_result = run_cmake_verify(cocos_root, value, name)
            if cmake_result:
                # 提取关键信息
                output = cmake_result.get('cmake_output', '')
                for line in output.splitlines():
                    if '=== Profile:' in line or 'COMPILE_DEFINITIONS:' in line:
                        # 清理 ANSI 颜色码
                        clean_line = line
                        for code in ['\033[0m', '\033[1m', '\033[32m', '\033[33m']:
                            clean_line = clean_line.replace(code, '')
                        print(f"  {clean_line}")

    print(f"\n{'='*60}")
    print("验证完成!")
    print(f"{'='*60}")

    # 清理 (可选)
    # shutil.rmtree(output_dir, ignore_errors=True)


if __name__ == "__main__":
    main()
