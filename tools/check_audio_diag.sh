#!/usr/bin/env bash
#
# check_audio_diag.sh
#
# Minimal Android build verification for the CC_AUDIO_DIAG compile switch.
#
# What it does:
#   1. Checks that the Android SDK (with adb) and Android NDK are both
#      discoverable. Fails fast with a clear message if either is missing,
#      so CI logs point to the exact gap instead of a cryptic Gradle error.
#   2. Runs `./gradlew :app:assembleDebug -PCC_AUDIO_DIAG=1` inside the
#      cpp-tests Android project, which exercises the full native build
#      (cocos audio backend + OpenSL ES) with diagnostics compiled in.
#   3. Prints the concrete `logcat` recipe that will collect structured
#      AudioDiag output from a running device / emulator.
#
# Usage (from repo root):
#     bash tools/check_audio_diag.sh
#
# Optional env:
#     ANDROID_SDK_ROOT  / ANDROID_HOME   -- Android SDK location
#     ANDROID_NDK_HOME  / ANDROID_NDK_ROOT / NDK_ROOT  -- Android NDK location
#     CC_AUDIO_DIAG_TRACE_ID=42           -- also print a per-audioID filter
#     CHECK_AUDIO_DIAG_DRY_RUN=1          -- skip the actual Gradle build
#
set -euo pipefail

RED=$'\033[31m'
GREEN=$'\033[32m'
YELLOW=$'\033[33m'
CYAN=$'\033[36m'
RESET=$'\033[0m'

SCRIPT_DIR="$(cd "$(dirname "${BASH_SOURCE[0]}")" && pwd)"
REPO_ROOT="$(cd "${SCRIPT_DIR}/.." && pwd)"
PROJECT_DIR="${REPO_ROOT}/tests/cpp-tests/proj.android"

log()  { printf '%s\n' "$*"; }
ok()   { printf '%s[ OK ]%s %s\n' "${GREEN}" "${RESET}" "$*"; }
warn() { printf '%s[WARN]%s %s\n' "${YELLOW}" "${RESET}" "$*"; }
err()  { printf '%s[ERR ]%s %s\n' "${RED}" "${RESET}" "$*" >&2; }
info() { printf '%s[INFO]%s %s\n' "${CYAN}" "${RESET}" "$*"; }

# -----------------------------------------------------------------------------
# 1. Locate Android SDK
# -----------------------------------------------------------------------------
if [ -n "${ANDROID_SDK_ROOT:-}" ]; then
    SDK_ROOT="${ANDROID_SDK_ROOT}"
elif [ -n "${ANDROID_HOME:-}" ]; then
    SDK_ROOT="${ANDROID_HOME}"
else
    SDK_ROOT=""
fi

if [ -z "${SDK_ROOT}" ] || [ ! -d "${SDK_ROOT}" ]; then
    err "Android SDK not found. ANDROID_SDK_ROOT / ANDROID_HOME is unset or the directory does not exist."
    err "Set ANDROID_SDK_ROOT to the Android SDK root (the directory that contains platform-tools/, ndk/, etc.)."
    exit 2
fi

ADB="${SDK_ROOT}/platform-tools/adb"
if [ ! -x "${ADB}" ] && ! command -v adb >/dev/null 2>&1; then
    err "adb not found at ${ADB} and not on PATH. Install the Android SDK platform-tools."
    exit 2
fi
ok "Android SDK: ${SDK_ROOT}"

# -----------------------------------------------------------------------------
# 2. Locate Android NDK
# -----------------------------------------------------------------------------
NDK_HOME=""
for candidate in \
    "${ANDROID_NDK_HOME:-}" \
    "${ANDROID_NDK_ROOT:-}" \
    "${NDK_ROOT:-}" \
    "${SDK_ROOT}/ndk-bundle" \
    "${SDK_ROOT}/ndk"/*; do
    if [ -n "${candidate}" ] && [ -d "${candidate}" ]; then
        NDK_HOME="${candidate}"
        break
    fi
done

# Resolve the single latest NDK under $SDK_ROOT/ndk if the wildcard matched "latest"
if [ -z "${NDK_HOME}" ]; then
    if [ -d "${SDK_ROOT}/ndk" ]; then
        # shellcheck disable=SC2012
        NDK_HOME="$(ls -1 "${SDK_ROOT}/ndk" 2>/dev/null | sort -V | tail -n1)"
        [ -n "${NDK_HOME}" ] && NDK_HOME="${SDK_ROOT}/ndk/${NDK_HOME}"
    fi
fi

if [ -z "${NDK_HOME}" ] || [ ! -d "${NDK_HOME}" ]; then
    err "Android NDK not found."
    err "Checked: ANDROID_NDK_HOME, ANDROID_NDK_ROOT, NDK_ROOT, ${SDK_ROOT}/ndk{,-bundle}/*"
    err "Install the NDK via Android Studio (SDK Manager → SDK Tools → NDK (Side by side))"
    err "or set ANDROID_NDK_HOME to a standalone NDK directory."
    exit 3
fi

if [ ! -x "${NDK_HOME}/build/cmake/android.toolchain.cmake" ] \
   && [ ! -f "${NDK_HOME}/toolchains/llvm/prebuilt/*/bin/clang" ] 2>/dev/null; then
    warn "NDK at ${NDK_HOME} does not look like a full NDK (missing toolchain file or clang)."
fi
ok "Android NDK: ${NDK_HOME}"

# -----------------------------------------------------------------------------
# 3. Build (unless dry-run)
# -----------------------------------------------------------------------------
if [ ! -f "${PROJECT_DIR}/gradlew" ]; then
    err "Gradle wrapper not found at ${PROJECT_DIR}/gradlew."
    err "Make sure you are inside the cocos2d-x repo and the cpp-tests project is intact."
    exit 4
fi

info "Project dir : ${PROJECT_DIR}"
info "CC_AUDIO_DIAG: ON (passed via -PCC_AUDIO_DIAG=1)"
info "Gradle task  : ./gradlew :app:assembleDebug -PCC_AUDIO_DIAG=1"

if [ "${CHECK_AUDIO_DIAG_DRY_RUN:-0}" = "1" ]; then
    warn "CHECK_AUDIO_DIAG_DRY_RUN=1 — skipping actual Gradle build."
else
    info "Launching Gradle build (this may take a while)..."
    (
        cd "${PROJECT_DIR}"
        chmod +x gradlew
        ./gradlew :app:assembleDebug -PCC_AUDIO_DIAG=1 --stacktrace
    )
    ok "Gradle build finished successfully with CC_AUDIO_DIAG=1"
fi

# -----------------------------------------------------------------------------
# 4. logcat recipes
# -----------------------------------------------------------------------------
TRACE_ID="${CC_AUDIO_DIAG_TRACE_ID:-}"
printf '\n%s===== logcat recipes =====%s\n' "${CYAN}" "${RESET}"

log "# All structured AudioDiag events:"
log "  adb logcat -v threadtime -s AudioDiag:I *:S"
log ""
log "# Engine-wide events only (id=-1):"
log "  adb logcat -v threadtime -s AudioDiag:I *:S | grep --line-buffered ' id=-1 '"
log ""
log "# Full lifecycle for a specific audioID (e.g. 42):"
log "  adb logcat -v threadtime -s AudioDiag:I *:S | grep --line-buffered ' id=42 \\| id=-1 '"
log ""
log "# OpenSL failure paths only:"
log "  adb logcat -v threadtime -s AudioDiag:I *:S | grep --line-buffered 'cat=OPENSLES.*fail\\|sl_return_.*fail'"
log ""
log "# stopAll chain:"
log "  adb logcat -v threadtime -s AudioDiag:I *:S | grep --line-buffered 'stopAll\\|stop\\b\\|head_at_end\\|destroy\\|safe_delete'"
log ""
log "# Background / foreground recovery:"
log "  adb logcat -v threadtime -s AudioDiag:I *:S | grep --line-buffered 'enter_background\\|enter_foreground\\|url_player_'"
log ""
log "# Resource recycling (preload / pcm-cache / dtor):"
log "  adb logcat -v threadtime -s AudioDiag:I *:S | grep --line-buffered 'cat=RESOURCE\\|clearPcmCache\\|clearAllPcmCaches\\|preload\\|dtor'"

if [ -n "${TRACE_ID}" ]; then
    printf '\n%s===== per-audioID filter (id=%s) =====%s\n' "${CYAN}" "${TRACE_ID}" "${RESET}"
    log "  adb logcat -v threadtime -s AudioDiag:I *:S | grep --line-buffered ' id=${TRACE_ID} \\| id=-1 '"
fi

ok "Done. See the recipes above to collect AudioDiag output from a device or emulator."
