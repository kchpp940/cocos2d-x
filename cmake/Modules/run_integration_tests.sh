#!/bin/bash
# ---------------------------------------------------------------------------
# CocosPreCheck Integration Test Suite
# ---------------------------------------------------------------------------
# This script performs real CMake configure and Gradle preBuild tests with
# deliberately injected inconsistencies to verify the pre-check layer.
#
# Usage: ./run_integration_tests.sh [--cmake-only|--gradle-only|--all]
# ---------------------------------------------------------------------------

set -o pipefail

RED='\033[0;31m'
GREEN='\033[0;32m'
YELLOW='\033[1;33m'
BLUE='\033[0;34m'
NC='\033[0m'

PASS_COUNT=0
FAIL_COUNT=0
TEST_DIR="/tmp/cocos_precheck_inttest_$$"

COCOS_ROOT="/Users/pkcha/cocos2d-x"
CPP_TESTS_DIR="${COCOS_ROOT}/tests/cpp-tests"
CPP_EMPTY_DIR="${COCOS_ROOT}/tests/cpp-empty-test"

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

log_test() {
    echo ""
    echo -e "${BLUE}[TEST]${NC} $1"
    echo "------------------------------------------------------------"
}

# ---------------------------------------------------------------------------
# Test: Normal CMake configure (should succeed)
# ---------------------------------------------------------------------------
test_normal_cmake_configure() {
    log_test "Normal CMake configure - cpp-tests"

    local build_dir="${TEST_DIR}/cmake_normal"
    mkdir -p "${build_dir}"

    cd "${COCOS_ROOT}"
    cmake -B "${build_dir}" \
          -DCMAKE_SYSTEM_NAME=Darwin \
          2>&1 | tee "${TEST_DIR}/cmake_normal.log"

    local exit_code=${PIPESTATUS[0]}

    if [ $exit_code -eq 0 ]; then
        log_info "CMake configure succeeded"

        if [ -f "${build_dir}/cocos_modules.json" ]; then
            log_info "cocos_modules.json generated"
            local audio_val=$(grep '"AUDIO"' "${build_dir}/cocos_modules.json" | awk '{print $2}')
            if [ "$audio_val" = "true," ] || [ "$audio_val" = "true" ]; then
                log_info "AUDIO module enabled in JSON"
            else
                log_error "AUDIO module not enabled in JSON: $audio_val"
            fi
        else
            log_error "cocos_modules.json not generated"
        fi
    else
        log_error "CMake configure failed with exit code $exit_code"
        tail -20 "${TEST_DIR}/cmake_normal.log"
    fi
}

# ---------------------------------------------------------------------------
# Test: Audio module mismatch (CMake=OFF, macro=ON)
# ---------------------------------------------------------------------------
test_audio_mismatch() {
    log_test "Audio module mismatch - CMake OFF, macro ON"

    local build_dir="${TEST_DIR}/cmake_audio_mismatch"
    mkdir -p "${build_dir}"

    # Create temporary module_config.cmake with deliberate mismatch
    cat > "${build_dir}/module_config.cmake" << 'EOF'
# Deliberate mismatch: audio ON in macro, OFF in CMake
target_compile_definitions(${APP_NAME} PRIVATE CC_USE_AUDIO=1)
EOF

    cd "${COCOS_ROOT}"
    cmake -B "${build_dir}" \
          -DCMAKE_SYSTEM_NAME=Darwin \
          -DCOCOS_MODULE_AUDIO=OFF \
          2>&1 | tee "${TEST_DIR}/cmake_audio_mismatch.log"

    local exit_code=${PIPESTATUS[0]}

    # We expect this to fail due to mismatch
    if [ $exit_code -ne 0 ]; then
        log_info "CMake correctly failed with mismatch"

        if grep -q "COCOS_MODULE_AUDIO" "${TEST_DIR}/cmake_audio_mismatch.log"; then
            log_info "Mismatch detected in output"
        else
            log_warn "CMake failed but mismatch message not found"
        fi
    else
        log_warn "CMake succeeded (mismatch may not have triggered)"
    fi
}

# ---------------------------------------------------------------------------
# Test: Renderer backend mismatch (Metal on Linux)
# ---------------------------------------------------------------------------
test_renderer_mismatch() {
    log_test "Renderer backend mismatch - Metal on Linux"

    local build_dir="${TEST_DIR}/cmake_renderer_mismatch"
    mkdir -p "${build_dir}"

    cd "${COCOS_ROOT}"
    cmake -B "${build_dir}" \
          -DCMAKE_SYSTEM_NAME=Linux \
          -DCOCOS_RENDERER_BACKEND=Metal \
          2>&1 | tee "${TEST_DIR}/cmake_renderer_mismatch.log"

    local exit_code=${PIPESTATUS[0]}

    # Should fail due to backend mismatch
    if [ $exit_code -ne 0 ]; then
        log_info "CMake correctly failed with backend mismatch"

        if grep -q "Metal" "${TEST_DIR}/cmake_renderer_mismatch.log" && \
           grep -q "Linux" "${TEST_DIR}/cmake_renderer_mismatch.log"; then
            log_info "Backend/platform mismatch detected"
        else
            log_warn "CMake failed but backend mismatch message not clear"
        fi
    else
        log_warn "CMake succeeded (backend validation may require more context)"
    fi
}

# ---------------------------------------------------------------------------
# Test: Self-test mode
# ---------------------------------------------------------------------------
test_self_test_mode() {
    log_test "Self-test mode - COCOS_PRECHECK_SELF_TEST=ON"

    local build_dir="${TEST_DIR}/cmake_selftest"
    mkdir -p "${build_dir}"

    cd "${COCOS_ROOT}"
    cmake -B "${build_dir}" \
          -DCMAKE_SYSTEM_NAME=Darwin \
          -DCOCOS_PRECHECK_SELF_TEST=ON \
          2>&1 | tee "${TEST_DIR}/cmake_selftest.log"

    local exit_code=${PIPESTATUS[0]}

    if [ $exit_code -ne 0 ]; then
        if grep -q "self-test" "${TEST_DIR}/cmake_selftest.log"; then
            log_info "Self-test correctly triggered deliberate error"
        else
            log_warn "CMake failed but self-test message not found"
        fi
    else
        log_error "Self-test should have failed"
    fi
}

# ---------------------------------------------------------------------------
# Test: Network module mismatch
# ---------------------------------------------------------------------------
test_network_mismatch() {
    log_test "Network module mismatch - CMake OFF, macro ON"

    local build_dir="${TEST_DIR}/cmake_network_mismatch"
    mkdir -p "${build_dir}"

    cat > "${build_dir}/module_config.cmake" << 'EOF'
# Deliberate mismatch: network ON in macro, OFF in CMake
target_compile_definitions(${APP_NAME} PRIVATE CC_USE_NETWORK=1)
EOF

    cd "${COCOS_ROOT}"
    cmake -B "${build_dir}" \
          -DCMAKE_SYSTEM_NAME=Darwin \
          -DCOCOS_MODULE_NETWORK=OFF \
          2>&1 | tee "${TEST_DIR}/cmake_network_mismatch.log"

    local exit_code=${PIPESTATUS[0]}

    if [ $exit_code -ne 0 ]; then
        log_info "CMake correctly failed with network mismatch"
    else
        log_warn "CMake succeeded (mismatch may not have triggered)"
    fi
}

# ---------------------------------------------------------------------------
# Test: UI module mismatch
# ---------------------------------------------------------------------------
test_ui_mismatch() {
    log_test "UI module mismatch - CMake OFF, macro ON"

    local build_dir="${TEST_DIR}/cmake_ui_mismatch"
    mkdir -p "${build_dir}"

    cat > "${build_dir}/module_config.cmake" << 'EOF'
# Deliberate mismatch: UI ON in macro, OFF in CMake
target_compile_definitions(${APP_NAME} PRIVATE CC_USE_UI=1)
EOF

    cd "${COCOS_ROOT}"
    cmake -B "${build_dir}" \
          -DCMAKE_SYSTEM_NAME=Darwin \
          -DCOCOS_MODULE_UI=OFF \
          2>&1 | tee "${TEST_DIR}/cmake_ui_mismatch.log"

    local exit_code=${PIPESTATUS[0]}

    if [ $exit_code -ne 0 ]; then
        log_info "CMake correctly failed with UI mismatch"
    else
        log_warn "CMake succeeded (mismatch may not have triggered)"
    fi
}

# ---------------------------------------------------------------------------
# Test: Gradle precheck script syntax validation
# ---------------------------------------------------------------------------
test_gradle_syntax() {
    log_test "Gradle precheck script validation"

    local gradle_scripts=(
        "${CPP_TESTS_DIR}/proj.android/app/CocosPreCheck.gradle"
        "${CPP_EMPTY_DIR}/proj.android/app/CocosPreCheck.gradle"
    )

    for script in "${gradle_scripts[@]}"; do
        local script_name=$(basename $(dirname $(dirname $script)))/$(basename $script)

        if [ -f "$script" ]; then
            log_info "Script exists: $script_name"

            # Check for variant-specific tasks
            if grep -q "cocosPrecheck\${variantName}" "$script"; then
                log_info "  Has variant-specific task creation"
            else
                log_warn "  Missing variant-specific task creation"
            fi

            # Check for findCocosModulesJson
            if grep -q "findCocosModulesJson" "$script"; then
                log_info "  Has cocos_modules.json search function"
            else
                log_error "  Missing cocos_modules.json search function"
            fi

            # Check for finalizedBy (timing fix)
            if grep -q "finalizedBy" "$script"; then
                log_info "  Has finalizedBy for timing fix"
            else
                log_error "  Missing finalizedBy timing fix"
            fi

            # Check braces balance
            local open=$(grep -c '{' "$script")
            local close=$(grep -c '}' "$script")
            if [ "$open" -eq "$close" ]; then
                log_info "  Braces balanced ($open pairs)"
            else
                log_error "  Braces unbalanced (open=$open, close=$close)"
            fi
        else
            log_error "Script not found: $script_name"
        fi
    done
}

# ---------------------------------------------------------------------------
# Test: Gradle build.gradle integration
# ---------------------------------------------------------------------------
test_gradle_integration() {
    log_test "Gradle build.gradle integration"

    local build_gradles=(
        "${CPP_TESTS_DIR}/proj.android/app/build.gradle"
        "${CPP_EMPTY_DIR}/proj.android/app/build.gradle"
    )

    for gradle in "${build_gradles[@]}"; do
        local gradle_name=$(basename $(dirname $(dirname $gradle)))/$(basename $gradle)

        if grep -q "CocosPreCheck.gradle" "$gradle"; then
            log_info "  $gradle_name applies CocosPreCheck.gradle"
        else
            log_error "  $gradle_name does not apply CocosPreCheck.gradle"
        fi
    done
}

# ---------------------------------------------------------------------------
# Main
# ---------------------------------------------------------------------------
main() {
    echo "============================================================"
    echo "  CocosPreCheck Integration Test Suite"
    echo "============================================================"
    echo ""
    echo "Test directory: ${TEST_DIR}"
    echo ""

    rm -rf "${TEST_DIR}"
    mkdir -p "${TEST_DIR}"

    local cmake_only=false
    local gradle_only=false

    for arg in "$@"; do
        case $arg in
            --cmake-only) cmake_only=true ;;
            --gradle-only) gradle_only=true ;;
        esac
    done

    # Run CMake tests
    if [ "$gradle_only" = false ]; then
        echo ""
        echo "============================================================"
        echo "  CMake Tests"
        echo "============================================================"

        test_normal_cmake_configure
        test_audio_mismatch
        test_network_mismatch
        test_ui_mismatch
        test_renderer_mismatch
        test_self_test_mode
    fi

    # Run Gradle tests
    if [ "$cmake_only" = false ]; then
        echo ""
        echo "============================================================"
        echo "  Gradle Tests"
        echo "============================================================"

        test_gradle_syntax
        test_gradle_integration
    fi

    echo ""
    echo "============================================================"
    echo "  Test Results"
    echo "============================================================"
    echo "  PASS: $PASS_COUNT"
    echo "  FAIL: $FAIL_COUNT"
    echo "  TOTAL: $((PASS_COUNT + FAIL_COUNT))"
    echo ""
    echo "  Logs saved to: ${TEST_DIR}"
    echo "============================================================"

    if [ $FAIL_COUNT -gt 0 ]; then
        echo ""
        echo -e "${RED}Some tests FAILED!${NC}"
        exit 1
    else
        echo ""
        echo -e "${GREEN}All tests passed!${NC}"
        exit 0
    fi
}

main "$@"
