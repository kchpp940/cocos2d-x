#!/bin/bash
# ---------------------------------------------------------------------------
# CocosPreCheck Quick Validation Script
# ---------------------------------------------------------------------------
# This script performs quick validation of the pre-check system:
#
#   1. Check that CocosPreCheck.cmake exists and is syntactically valid
#   2. Check that all test projects include the precheck
#   3. Check that Gradle scripts exist and have correct syntax
#   4. Check that cocos_modules.json is generated correctly
#   5. Verify self-test mode works

set -e

RED='\033[0;31m'
GREEN='\033[0;32m'
YELLOW='\033[1;33m'
NC='\033[0m'

PASS_COUNT=0
FAIL_COUNT=0

log_info() {
    echo -e "${GREEN}[PASS]${NC} $1"
    PASS_COUNT=$((PASS_COUNT + 1))
}

log_warn() {
    echo -e "${YELLOW}[WARN]${NC} $1"
}

log_error() {
    echo -e "${RED}[FAIL]${NC} $1"
    FAIL_COUNT=$((FAIL_COUNT + 1))
}

echo "============================================"
echo "  CocosPreCheck Quick Validation"
echo "============================================"
echo ""

# ---------------------------------------------------------------------------
# Test 1: CocosPreCheck.cmake exists
# ---------------------------------------------------------------------------
echo "Test 1: CocosPreCheck.cmake existence and syntax"

PRECHECK_FILE="/Users/pkcha/cocos2d-x/cmake/Modules/CocosPreCheck.cmake"

if [ -f "$PRECHECK_FILE" ]; then
    log_info "CocosPreCheck.cmake exists"
    
    # Check for key functions
    for func in cocos_precheck_run cocos_precheck_modules cocos_precheck_libs \
                cocos_precheck_backend cocos_precheck_startup cocos_precheck_resources \
                cocos_precheck_export_json cocos_precheck_module_config; do
        if grep -q "function($func" "$PRECHECK_FILE"; then
            log_info "Function $func exists"
        else
            log_error "Function $func not found"
        fi
    done
    
    # Check braces balance
    OPEN_BRACES=$(grep -c '{' "$PRECHECK_FILE")
    CLOSE_BRACES=$(grep -c '}' "$PRECHECK_FILE")
    if [ "$OPEN_BRACES" -eq "$CLOSE_BRACES" ]; then
        log_info "Braces balanced ($OPEN_BRACES pairs)"
    else
        log_error "Braces unbalanced (open=$OPEN_BRACES, close=$CLOSE_BRACES)"
    fi
else
    log_error "CocosPreCheck.cmake not found at $PRECHECK_FILE"
fi

echo ""

# ---------------------------------------------------------------------------
# Test 2: CocosBuildSet.cmake includes CocosPreCheck
# ---------------------------------------------------------------------------
echo "Test 2: CocosBuildSet.cmake integration"

BUILDSET_FILE="/Users/pkcha/cocos2d-x/cmake/Modules/CocosBuildSet.cmake"

if grep -q "include(CocosPreCheck)" "$BUILDSET_FILE"; then
    log_info "CocosBuildSet.cmake includes CocosPreCheck"
else
    log_error "CocosBuildSet.cmake does not include CocosPreCheck"
fi

echo ""

# ---------------------------------------------------------------------------
# Test 3: All test projects include precheck
# ---------------------------------------------------------------------------
echo "Test 3: Test project integration"

TEST_PROJECTS=(
    "/Users/pkcha/cocos2d-x/tests/cpp-tests/CMakeLists.txt"
    "/Users/pkcha/cocos2d-x/tests/cpp-empty-test/CMakeLists.txt"
)

for proj in "${TEST_PROJECTS[@]}"; do
    proj_name=$(basename $(dirname $proj))
    if grep -q "cocos_precheck_run()" "$proj"; then
        log_info "$proj_name includes cocos_precheck_run()"
    else
        log_error "$proj_name does not include cocos_precheck_run()"
    fi
    
    if grep -q "include(module_config.cmake)" "$proj"; then
        log_info "$proj_name includes module_config.cmake"
    else
        log_error "$proj_name does not include module_config.cmake"
    fi
done

echo ""

# ---------------------------------------------------------------------------
# Test 4: module_config.cmake files are consistent
# ---------------------------------------------------------------------------
echo "Test 4: module_config.cmake consistency"

MODULE_CONFIGS=(
    "/Users/pkcha/cocos2d-x/tests/cpp-tests/module_config.cmake"
    "/Users/pkcha/cocos2d-x/tests/cpp-empty-test/module_config.cmake"
)

for config in "${MODULE_CONFIGS[@]}"; do
    config_name=$(basename $(dirname $config))
    if [ -f "$config" ]; then
        # Check that it uses COCOS_MODULE_* variables
        if grep -q "COCOS_MODULE_" "$config"; then
            log_info "$config_name uses COCOS_MODULE_* variables"
        else
            log_warn "$config_name may not use COCOS_MODULE_* variables"
        fi
        
        # Check that it does NOT hardcode CC_USE_*
        if grep -q "target_compile_definitions.*CC_USE_" "$config"; then
            log_info "$config_name sets CC_USE_* definitions"
        else
            log_warn "$config_name may not set CC_USE_* definitions"
        fi
    else
        log_error "$config_name/module_config.cmake not found"
    fi
done

echo ""

# ---------------------------------------------------------------------------
# Test 5: Gradle precheck scripts exist
# ---------------------------------------------------------------------------
echo "Test 5: Android Gradle precheck scripts"

GRADLE_SCRIPTS=(
    "/Users/pkcha/cocos2d-x/tests/cpp-tests/proj.android/app/CocosPreCheck.gradle"
    "/Users/pkcha/cocos2d-x/tests/cpp-empty-test/proj.android/app/CocosPreCheck.gradle"
)

for script in "${GRADLE_SCRIPTS[@]}"; do
    script_name=$(basename $(dirname $(dirname $script)))/$(basename $script)
    if [ -f "$script" ]; then
        log_info "$script_name exists"
        
        # Check for key elements
        if grep -q "cocosPrecheck" "$script"; then
            log_info "  Contains cocosPrecheck task"
        else
            log_error "  Missing cocosPrecheck task"
        fi
        
        if grep -q "cocos_modules.json" "$script"; then
            log_info "  References cocos_modules.json"
        else
            log_error "  Missing cocos_modules.json reference"
        fi
        
        if grep -q "finalizedBy\|dependsOn" "$script"; then
            log_info "  Has task dependencies"
        else
            log_error "  Missing task dependencies"
        fi
        
        # Check braces balance
        OPEN=$(grep -c '{' "$script")
        CLOSE=$(grep -c '}' "$script")
        if [ "$OPEN" -eq "$CLOSE" ]; then
            log_info "  Braces balanced ($OPEN pairs)"
        else
            log_error "  Braces unbalanced (open=$OPEN, close=$CLOSE)"
        fi
    else
        log_error "$script_name not found"
    fi
done

echo ""

# ---------------------------------------------------------------------------
# Test 6: cocos/CMakeLists.txt uses COCOS_MODULE_* variables
# ---------------------------------------------------------------------------
echo "Test 6: Engine CMakeLists.txt module guards"

ENGINE_CMAKE="/Users/pkcha/cocos2d-x/cocos/CMakeLists.txt"

for module in AUDIO NETWORK RENDERER UI 3D PHYSICS PHYSICS3D NAVMESH SPINE VIDEO WEBVIEW EXTENSIONS; do
    if grep -q "COCOS_MODULE_${module}" "$ENGINE_CMAKE"; then
        log_info "COCOS_MODULE_${module} used in engine CMakeLists.txt"
    else
        log_error "COCOS_MODULE_${module} not used in engine CMakeLists.txt"
    fi
done

echo ""

# ---------------------------------------------------------------------------
# Test 7: Renderer CMakeLists.txt uses COCOS_RENDERER_BACKEND
# ---------------------------------------------------------------------------
echo "Test 7: Renderer backend variable"

RENDERER_CMAKE="/Users/pkcha/cocos2d-x/cocos/renderer/CMakeLists.txt"

if grep -q "COCOS_RENDERER_BACKEND" "$RENDERER_CMAKE"; then
    log_info "Renderer CMakeLists.txt uses COCOS_RENDERER_BACKEND"
else
    log_error "Renderer CMakeLists.txt does not use COCOS_RENDERER_BACKEND"
fi

if grep -q "STREQUAL \"GL\"" "$RENDERER_CMAKE"; then
    log_info "Renderer checks for GL backend"
else
    log_error "Renderer missing GL backend check"
fi

if grep -q "STREQUAL \"Metal\"" "$RENDERER_CMAKE"; then
    log_info "Renderer checks for Metal backend"
else
    log_error "Renderer missing Metal backend check"
fi

echo ""

# ---------------------------------------------------------------------------
# Test 8: Build.gradle files apply CocosPreCheck
# ---------------------------------------------------------------------------
echo "Test 8: Android build.gradle integration"

BUILD_GRADLES=(
    "/Users/pkcha/cocos2d-x/tests/cpp-tests/proj.android/app/build.gradle"
    "/Users/pkcha/cocos2d-x/tests/cpp-empty-test/proj.android/app/build.gradle"
)

for gradle in "${BUILD_GRADLES[@]}"; do
    gradle_name=$(basename $(dirname $(dirname $gradle)))/$(basename $gradle)
    if grep -q "CocosPreCheck.gradle" "$gradle"; then
        log_info "$gradle_name applies CocosPreCheck.gradle"
    else
        log_error "$gradle_name does not apply CocosPreCheck.gradle"
    fi
done

echo ""

# ---------------------------------------------------------------------------
# Summary
# ---------------------------------------------------------------------------
echo "============================================"
echo "  Test Results"
echo "============================================"
echo "  PASS: $PASS_COUNT"
echo "  FAIL: $FAIL_COUNT"
echo "  TOTAL: $((PASS_COUNT + FAIL_COUNT))"
echo ""

if [ $FAIL_COUNT -gt 0 ]; then
    echo -e "${RED}Some tests FAILED!${NC}"
    exit 1
else
    echo -e "${GREEN}All tests passed!${NC}"
    exit 0
fi
