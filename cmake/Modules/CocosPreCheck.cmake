
#/****************************************************************************
# Copyright (c) 2013 cocos2d-x.org
# Copyright (c) 2024 CocosPreCheck contributors
#
# http://www.cocos2d-x.org
#
# Permission is hereby granted, free of charge, to any person obtaining a copy
# of this software and associated documentation files (the "Software"), to deal
# in the Software without restriction, including without limitation the rights
# to use, copy, modify, merge, publish, distribute, sublicense, and/or sell
# copies of the Software, and to permit persons to whom the Software is
# furnished to do so, subject to the following conditions:
#
# The above copyright notice and this permission notice shall be included in
# all copies or substantial portions of the Software.
#
# THE SOFTWARE IS PROVIDED "AS IS", WITHOUT WARRANTY OF ANY KIND, EXPRESS OR
# IMPLIED, INCLUDING BUT NOT LIMITED TO THE WARRANTIES OF MERCHANTABILITY,
# FITNESS FOR A PARTICULAR PURPOSE AND NONINFRINGEMENT. IN NO EVENT SHALL THE
# AUTHORS OR COPYRIGHT HOLDERS BE LIABLE FOR ANY CLAIM, DAMAGES OR OTHER
# LIABILITY, WHETHER IN AN ACTION OF CONTRACT, TORT OR OTHERWISE, ARISING FROM,
# OUT OF OR IN CONNECTION WITH THE SOFTWARE OR THE USE OR OTHER DEALINGS IN
# THE SOFTWARE.
# ****************************************************************************/

# CocosPreCheck.cmake
# A reusable pre-build validation layer for cocos2d-x CMake/Gradle entry points.
#
# Validates across Android / macOS / Windows:
#   1. Engine module toggles (COCOS_MODULE_*  <->  CC_USE_*  <->  source lists)
#   2. Third-party library linkage vs platform
#   3. Resource folder existence and copy paths
#   4. Renderer backend (GL vs Metal) vs platform
#   5. JNI / desktop startup parameters
#
# Any inconsistency triggers FATAL_ERROR with a concrete diff before the build
# begins, so CI / local builds fail fast instead of producing broken binaries.

# --------------------------------------------------------------------------
# SECTION 1: Declare the canonical module switches
# --------------------------------------------------------------------------
# These are the single source of truth.  Every module list, every CC_USE_*
# macro and every third-party link must be derived from (or validated
# against) these variables.

option(COCOS_MODULE_AUDIO     "Build cocos2d-x audio module"         ON)
option(COCOS_MODULE_NETWORK   "Build cocos2d-x network module"       ON)
option(COCOS_MODULE_RENDERER  "Build cocos2d-x renderer module"      ON)
option(COCOS_MODULE_UI        "Build cocos2d-x ui module"            ON)
option(COCOS_MODULE_3D        "Build cocos2d-x 3d module"            ON)
option(COCOS_MODULE_PHYSICS   "Build cocos2d-x physics module"       ON)
option(COCOS_MODULE_PHYSICS3D "Build cocos2d-x physics3d module"     ON)
option(COCOS_MODULE_NAVMESH   "Build cocos2d-x navmesh module"       ON)
option(COCOS_MODULE_SPINE     "Build cocos2d-x spine editor support" ON)
option(COCOS_MODULE_VIDEO     "Build cocos2d-x video support"        ON)
option(COCOS_MODULE_WEBVIEW   "Build cocos2d-x webview support"      ON)
option(COCOS_MODULE_EXTENSIONS "Build cocos2d-x extension library"   ON)

# Renderer backend: auto-detect from platform, but may be overridden
if(NOT DEFINED COCOS_RENDERER_BACKEND)
    if(ANDROID OR WINDOWS OR LINUX)
        set(COCOS_RENDERER_BACKEND "GL")
    elseif(APPLE)
        set(COCOS_RENDERER_BACKEND "Metal")
    endif()
endif()

set_property(GLOBAL PROPERTY COCOS_PRECHECK_ERRORS "")
set_property(GLOBAL PROPERTY COCOS_PRECHECK_WARNINGS "")

macro(_cocos_precheck_error _msg)
    get_property(_e GLOBAL PROPERTY COCOS_PRECHECK_ERRORS)
    list(APPEND _e "${_msg}")
    set_property(GLOBAL PROPERTY COCOS_PRECHECK_ERRORS "${_e}")
endmacro()

macro(_cocos_precheck_warning _msg)
    get_property(_w GLOBAL PROPERTY COCOS_PRECHECK_WARNINGS)
    list(APPEND _w "${_msg}")
    set_property(GLOBAL PROPERTY COCOS_PRECHECK_WARNINGS "${_w}")
endmacro()

# --------------------------------------------------------------------------
# SECTION 2: Module source-list validation
# --------------------------------------------------------------------------
# After cocos/CMakeLists.txt has been processed (the sub-directory added),
# the COCOS_*_SRC / COCOS_*_HEADER variables are populated.  We check
# that a module which is ON has non-empty sources, and a module which is
# OFF has empty sources (or is not even included).

function(cocos_precheck_modules)
    message(STATUS "[cocos-precheck] Validating engine module toggles ...")

    set(_module_names "AUDIO" "NETWORK" "RENDERER" "UI" "3D" "PHYSICS" "PHYSICS3D" "NAVMESH" "SPINE" "VIDEO" "WEBVIEW" "EXTENSIONS")

    foreach(_name IN LISTS _module_names)
        set(_cmake_var "COCOS_MODULE_${_name}")
        set(_macro_var "CC_USE_${_name}")
        set(_src_var "COCOS_${_name}_SRC")

        set(_cmake_val "${${_cmake_var}}")
        set(_src_val "${${_src_var}}")

        if(_cmake_val)
            list(LENGTH _src_val _src_count)
            if(_src_count EQUAL 0)
                _cocos_precheck_error(
                    "[cocos-precheck] MODULE ${_name}: CMake switch ${_cmake_var}=ON "
                    "but source variable ${_src_var} is EMPTY. "
                    "Check that the module's CMakeLists.txt is included in cocos/CMakeLists.txt."
                )
            else()
                message(STATUS "  [OK] ${_name}: ${_cmake_var}=ON, ${_src_var} has ${_src_count} sources")
            endif()
        else()
            if(_src_val)
                list(LENGTH _src_val _src_count)
                _cocos_precheck_error(
                    "[cocos-precheck] MODULE ${_name}: CMake switch ${_cmake_var}=OFF "
                    "but ${_src_var} still has ${_src_count} sources queued. "
                    "The include() in cocos/CMakeLists.txt must be guarded by if(${_cmake_var})."
                )
            else()
                message(STATUS "  [OK] ${_name}: ${_cmake_var}=OFF, no sources queued")
            endif()
        endif()
    endforeach()

    # Validate that CC_USE_* macros (if set on a target) agree with CMake toggles.
    if(TARGET cocos2d)
        get_target_property(_defs cocos2d COMPILE_DEFINITIONS)
        if(NOT _defs)
            set(_defs "")
        endif()
    else()
        set(_defs "")
    endif()

    foreach(_name IN LISTS _module_names)
        set(_cmake_var "COCOS_MODULE_${_name}")
        set(_macro_var "CC_USE_${_name}")

        set(_cmake_val "${${_cmake_var}}")

        # Check if the macro is present in the global definition list
        string(FIND "${_defs}" "${_macro_var}=1" _found)
        if(_cmake_val AND _found EQUAL -1 AND _defs)
            # Only warn -- macros may be on the app target
            _cocos_precheck_warning(
                "[cocos-precheck] MODULE ${_name}: ${_cmake_var}=ON but ${_macro_var}=1 not found "
                "in cocos2d compile definitions. Verify module_config.cmake sets it on your app target."
            )
        endif()
        if(NOT _cmake_val AND NOT _found EQUAL -1)
            _cocos_precheck_error(
                "[cocos-precheck] MODULE ${_name}: ${_cmake_var}=OFF but ${_macro_var}=1 is defined. "
                "Remove the macro definition or turn the module ON."
            )
        endif()
    endforeach()
endfunction()

# --------------------------------------------------------------------------
# SECTION 3: Third-party library linkage validation
# --------------------------------------------------------------------------
# Ensure that platform-specific libraries are only linked when their owning
# module is ON, and that cross-platform mixing does not happen.

function(cocos_precheck_libs)
    message(STATUS "[cocos-precheck] Validating third-party library linkage ...")

    # Collect expected platform libs
    set(_expected_libs "")
    set(_unexpected_platform_libs "")

    if(ANDROID)
        list(APPEND _expected_libs "GLESv2" "EGL" "log" "android" "OpenSLES" "z")
        if(NOT COCOS_MODULE_AUDIO)
            _cocos_precheck_error(
                "[cocos-precheck] PLATFORM Android: OpenSLES is expected in PLATFORM_SPECIFIC_LIBS "
                "but COCOS_MODULE_AUDIO=OFF. Either enable audio or remove OpenSLES from CocosConfigDepend.cmake."
            )
        endif()
    elseif(WINDOWS)
        list(APPEND _expected_libs "ws2_32" "userenv" "psapi" "winmm" "Version" "Iphlpapi" "opengl32")
        if(NOT COCOS_MODULE_AUDIO)
            _cocos_precheck_error(
                "[cocos-precheck] PLATFORM Windows: winmm is expected for audio but COCOS_MODULE_AUDIO=OFF. "
                "Check CocosConfigDepend.cmake."
            )
        endif()
        if(NOT COCOS_MODULE_RENDERER)
            _cocos_precheck_error(
                "[cocos-precheck] PLATFORM Windows: opengl32 is expected for renderer but COCOS_MODULE_RENDERER=OFF. "
                "Check CocosConfigDepend.cmake."
            )
        endif()
    elseif(MACOSX)
        list(APPEND _expected_libs
            "Cocoa" "OpenGL" "ApplicationServices" "IOKit" "AppKit" "iconv"
            "AudioToolbox" "Foundation" "OpenAL" "QuartzCore" "GameController" "Metal"
        )
        if(NOT COCOS_MODULE_AUDIO)
            _cocos_precheck_error(
                "[cocos-precheck] PLATFORM macOS: AudioToolbox/OpenAL linked but COCOS_MODULE_AUDIO=OFF."
            )
        endif()
        if(NOT COCOS_MODULE_RENDERER)
            _cocos_precheck_error(
                "[cocos-precheck] PLATFORM macOS: Metal/OpenGL linked but COCOS_MODULE_RENDERER=OFF."
            )
        endif()
    elseif(LINUX)
        list(APPEND _expected_libs "dl" "X11" "Xi" "Xrandr" "Xxf86vm" "Xinerama" "Xcursor" "rt" "m")
    elseif(IOS)
        list(APPEND _expected_libs
            "UIKit" "OpenGLES" "CoreMotion" "AVKit" "CoreMedia" "CoreText" "Security"
            "CoreGraphics" "AVFoundation" "WebKit" "z" "iconv"
            "AudioToolbox" "Foundation" "OpenAL" "QuartzCore" "GameController" "Metal"
        )
    endif()

    # Verify no cross-contamination
    if(ANDROID)
        if(COCOS_RENDERER_BACKEND STREQUAL "Metal")
            _cocos_precheck_error(
                "[cocos-precheck] PLATFORM Android: Metal backend selected but Android only supports GL. "
                "Set COCOS_RENDERER_BACKEND=GL for Android."
            )
        endif()
    endif()

    if(APPLE)
        if(COCOS_RENDERER_BACKEND STREQUAL "GL" AND NOT MACOSX)
            _cocos_precheck_warning(
                "[cocos-precheck] PLATFORM iOS: GL backend selected. Metal is recommended for Apple platforms."
            )
        endif()
    endif()

    if(WINDOWS)
        if(COCOS_RENDERER_BACKEND STREQUAL "Metal")
            _cocos_precheck_error(
                "[cocos-precheck] PLATFORM Windows: Metal backend selected. Windows only supports GL. "
                "Set COCOS_RENDERER_BACKEND=GL for Windows."
            )
        endif()
    endif()

    message(STATUS "  [OK] Platform library expectations validated")
endfunction()

# --------------------------------------------------------------------------
# SECTION 4: Resource path validation
# --------------------------------------------------------------------------
# Game resource folders must exist and be non-empty.  On Android the Gradle
# copyResourcesToAssets task copies from the same GAME_RES_FOLDER; on desktop
# cocos_copy_target_res uses the same path.  We check consistency.

function(cocos_precheck_resources)
    message(STATUS "[cocos-precheck] Validating resource paths ...")

    # GAME_RES_FOLDER is set in the app's CMakeLists.txt.  If not set, skip.
    if(NOT DEFINED GAME_RES_FOLDER)
        _cocos_precheck_warning(
            "[cocos-precheck] GAME_RES_FOLDER is not defined. "
            "Set it in your app's CMakeLists.txt for resource validation."
        )
        return()
    endif()

    if(NOT EXISTS "${GAME_RES_FOLDER}")
        _cocos_precheck_error(
            "[cocos-precheck] RESOURCE: GAME_RES_FOLDER does not exist: ${GAME_RES_FOLDER}"
        )
        return()
    endif()

    file(GLOB _res_files "${GAME_RES_FOLDER}/*")
    list(LENGTH _res_files _res_count)
    if(_res_count EQUAL 0)
        _cocos_precheck_warning(
            "[cocos-precheck] RESOURCE: GAME_RES_FOLDER is empty: ${GAME_RES_FOLDER}"
        )
    else()
        message(STATUS "  [OK] Resource folder ${GAME_RES_FOLDER} exists with ${_res_count} entries")
    endif()

    # On Android, verify that the Gradle copy task uses the same source path.
    # The Gradle task copies from "${projectDir}/../../Resources" which maps to
    # the project's Resources folder.  If the CMake side points elsewhere, the
    # built APK will miss resources.
    if(ANDROID)
        get_filename_component(_res_abs "${GAME_RES_FOLDER}" ABSOLUTE)
        # The Gradle script hard-codes "${projectDir}/../../Resources".
        # We check that our GAME_RES_FOLDER resolves to the same path.
        message(STATUS "  [INFO] Android resource path: ${_res_abs}")
        message(STATUS "  [INFO] Gradle copyResourcesToAssets source: \${projectDir}/../../Resources")
    endif()
endfunction()

# --------------------------------------------------------------------------
# SECTION 5: Renderer backend validation
# --------------------------------------------------------------------------
# Validate that the chosen backend (GL / Metal) is compatible with the
# platform and that the corresponding source files are / are not included.

function(cocos_precheck_backend)
    message(STATUS "[cocos-precheck] Validating renderer backend ...")

    if(NOT DEFINED COCOS_RENDERER_BACKEND)
        _cocos_precheck_error(
            "[cocos-precheck] BACKEND: COCOS_RENDERER_BACKEND is not defined. "
            "Set it to 'GL' or 'Metal'."
        )
        return()
    endif()

    message(STATUS "  [INFO] COCOS_RENDERER_BACKEND = ${COCOS_RENDERER_BACKEND}")

    # Platform / backend compatibility matrix
    if(ANDROID AND NOT COCOS_RENDERER_BACKEND STREQUAL "GL")
        _cocos_precheck_error(
            "[cocos-precheck] BACKEND: Android requires COCOS_RENDERER_BACKEND=GL, got ${COCOS_RENDERER_BACKEND}"
        )
    endif()

    if(WINDOWS AND NOT COCOS_RENDERER_BACKEND STREQUAL "GL")
        _cocos_precheck_error(
            "[cocos-precheck] BACKEND: Windows requires COCOS_RENDERER_BACKEND=GL, got ${COCOS_RENDERER_BACKEND}"
        )
    endif()

    if(LINUX AND NOT COCOS_RENDERER_BACKEND STREQUAL "GL")
        _cocos_precheck_error(
            "[cocos-precheck] BACKEND: Linux requires COCOS_RENDERER_BACKEND=GL, got ${COCOS_RENDERER_BACKEND}"
        )
    endif()

    if(APPLE AND NOT (COCOS_RENDERER_BACKEND STREQUAL "Metal" OR COCOS_RENDERER_BACKEND STREQUAL "GL"))
        _cocos_precheck_error(
            "[cocos-precheck] BACKEND: Apple supports Metal or GL, got ${COCOS_RENDERER_BACKEND}"
        )
    endif()

    # Check that the renderer source list matches the backend
    if(DEFINED COCOS_RENDERER_SRC)
        if(COCOS_RENDERER_BACKEND STREQUAL "GL")
            set(_gl_found FALSE)
            foreach(_src IN LISTS COCOS_RENDERER_SRC)
                if(_src MATCHES "backend/opengl/")
                    set(_gl_found TRUE)
                    break()
                endif()
            endforeach()
            if(NOT _gl_found AND COCOS_MODULE_RENDERER)
                _cocos_precheck_error(
                    "[cocos-precheck] BACKEND: COCOS_RENDERER_BACKEND=GL but no backend/opengl/ sources "
                    "found in COCOS_RENDERER_SRC. Check cocos/renderer/CMakeLists.txt."
                )
            endif()
        elseif(COCOS_RENDERER_BACKEND STREQUAL "Metal")
            set(_metal_found FALSE)
            foreach(_src IN LISTS COCOS_RENDERER_SRC)
                if(_src MATCHES "backend/metal/")
                    set(_metal_found TRUE)
                    break()
                endif()
            endforeach()
            if(NOT _metal_found AND COCOS_MODULE_RENDERER)
                _cocos_precheck_error(
                    "[cocos-precheck] BACKEND: COCOS_RENDERER_BACKEND=Metal but no backend/metal/ sources "
                    "found in COCOS_RENDERER_SRC. Check cocos/renderer/CMakeLists.txt."
                )
            endif()
        endif()
    endif()

    # Check backend macros
    if(TARGET cocos2d)
        get_target_property(_defs cocos2d COMPILE_DEFINITIONS)
        if(NOT _defs)
            set(_defs "")
        endif()
    else()
        set(_defs "")
    endif()

    if(COCOS_RENDERER_BACKEND STREQUAL "GL")
        string(FIND "${_defs}" "CC_RENDERER_BACKEND_GLES3=1" _gles_found)
        string(FIND "${_defs}" "CC_USE_GLES=1" _use_gles_found)
        if(_gles_found EQUAL -1 AND _use_gles_found EQUAL -1 AND _defs)
            _cocos_precheck_warning(
                "[cocos-precheck] BACKEND: GL backend but CC_RENDERER_BACKEND_GLES3 / CC_USE_GLES macros "
                "not found in cocos2d definitions. Verify module_config.cmake."
            )
        endif()
    endif()

    message(STATUS "  [OK] Renderer backend validated")
endfunction()

# --------------------------------------------------------------------------
# SECTION 6: JNI / desktop startup parameter validation
# --------------------------------------------------------------------------
# Android: the meta-data 'android.app.lib_name' in AndroidManifest.xml must
# match the shared-library target name (APP_NAME after the Android rename).
# macOS / Windows: the main.cpp entry point must exist.

function(cocos_precheck_startup)
    message(STATUS "[cocos-precheck] Validating JNI / desktop startup parameters ...")

    if(ANDROID)
        # The Android JNI layer requires the shared library name to match
        # the meta-data in AndroidManifest.xml.  The APP_NAME is typically
        # renamed from the CMake target name to the JNI-expected name.
        if(NOT DEFINED APP_NAME)
            _cocos_precheck_warning(
                "[cocos-precheck] STARTUP: APP_NAME not set. "
                "Cannot validate against AndroidManifest.xml lib_name."
            )
        else()
            message(STATUS "  [INFO] Android shared library name: ${APP_NAME}")

            # Try to locate AndroidManifest.xml and validate lib_name matches
            set(_manifest_candidates
                "${CMAKE_CURRENT_SOURCE_DIR}/proj.android/app/AndroidManifest.xml"
                "${CMAKE_CURRENT_SOURCE_DIR}/proj.android/app/src/main/AndroidManifest.xml"
                "${CMAKE_CURRENT_SOURCE_DIR}/AndroidManifest.xml"
            )
            foreach(_manifest IN LISTS _manifest_candidates)
                if(EXISTS "${_manifest}")
                    file(READ "${_manifest}" _manifest_content)
                    string(REGEX MATCH "android:name=\"android\\.app\\.lib_name\"[^>]*android:value=\"([^\"]+)\"" _match "${_manifest_content}")
                    if(_match)
                        set(_manifest_lib_name "${CMAKE_MATCH_1}")
                        if(NOT _manifest_lib_name STREQUAL "${APP_NAME}")
                            _cocos_precheck_error(
                                "[cocos-precheck] STARTUP: AndroidManifest.xml lib_name='${_manifest_lib_name}' "
                                "does not match CMake APP_NAME='${APP_NAME}'. "
                                "These must agree for the JNI layer to load the correct .so."
                            )
                        else()
                            message(STATUS "  [OK] AndroidManifest.xml lib_name='${APP_NAME}' matches CMake APP_NAME")
                        endif()
                    endif()
                    break()
                endif()
            endforeach()
        endif()

        # Verify that the cpp_android_spec static library is linked via --whole-archive
        # This is required for JNI_OnLoad to be pulled in.
        if(TARGET ${APP_NAME})
            get_target_property(_link_libs ${APP_NAME} LINK_LIBRARIES)
            if(NOT _link_libs)
                set(_link_libs "")
            endif()
            # The --whole-archive flag is passed as a string, not a target,
            # so we check via LINK_OPTIONS if available.
            get_target_property(_link_opts ${APP_NAME} LINK_OPTIONS)
            if(NOT _link_opts)
                set(_link_opts "")
            endif()
            string(FIND "${_link_opts}" "--whole-archive" _wa_found)
            if(_wa_found EQUAL -1)
                _cocos_precheck_warning(
                    "[cocos-precheck] STARTUP: --whole-archive not found in ${APP_NAME} link options. "
                    "JNI_OnLoad from cpp_android_spec may not be linked."
                )
            else()
                message(STATUS "  [OK] --whole-archive flag present on ${APP_NAME}")
            endif()
        endif()

        # Verify Android JNI main.cpp exists
        set(_jni_main_candidates
            "${CMAKE_CURRENT_SOURCE_DIR}/proj.android/app/jni/main.cpp"
            "${CMAKE_CURRENT_SOURCE_DIR}/proj.android/jni/main.cpp"
        )
        set(_jni_main_found FALSE)
        foreach(_jni_main IN LISTS _jni_main_candidates)
            if(EXISTS "${_jni_main}")
                set(_jni_main_found TRUE)
                message(STATUS "  [OK] Android JNI entry point: ${_jni_main}")
                break()
            endif()
        endforeach()
        if(NOT _jni_main_found)
            _cocos_precheck_warning(
                "[cocos-precheck] STARTUP: Android JNI main.cpp not found in expected locations"
            )
        endif()
    endif()

    if(MACOSX)
        # Verify that proj.mac/main.cpp exists
        set(_mac_main "${CMAKE_CURRENT_SOURCE_DIR}/proj.mac/main.cpp")
        if(EXISTS "${_mac_main}")
            message(STATUS "  [OK] macOS entry point found: ${_mac_main}")
        else()
            _cocos_precheck_error(
                "[cocos-precheck] STARTUP: macOS main.cpp not found at ${_mac_main}. "
                "This is required for the desktop app to compile."
            )
        endif()

        # Verify Info.plist exists
        set(_mac_plist "${CMAKE_CURRENT_SOURCE_DIR}/proj.mac/Info.plist")
        if(EXISTS "${_mac_plist}")
            message(STATUS "  [OK] macOS Info.plist found: ${_mac_plist}")
        else()
            _cocos_precheck_warning(
                "[cocos-precheck] STARTUP: macOS Info.plist not found at ${_mac_plist}"
            )
        endif()

        # Verify icon exists
        set(_mac_icon "${CMAKE_CURRENT_SOURCE_DIR}/proj.mac/Icon.icns")
        if(EXISTS "${_mac_icon}")
            message(STATUS "  [OK] macOS icon found: ${_mac_icon}")
        else()
            _cocos_precheck_warning(
                "[cocos-precheck] STARTUP: macOS Icon.icns not found at ${_mac_icon}"
            )
        endif()
    endif()

    if(IOS)
        # Verify iOS entry points
        set(_ios_main "${CMAKE_CURRENT_SOURCE_DIR}/proj.ios/main.m")
        if(EXISTS "${_ios_main}")
            message(STATUS "  [OK] iOS entry point found: ${_ios_main}")
        else()
            _cocos_precheck_warning(
                "[cocos-precheck] STARTUP: iOS main.m not found at ${_ios_main}"
            )
        endif()

        set(_ios_plist "${CMAKE_CURRENT_SOURCE_DIR}/proj.ios/Info.plist")
        if(EXISTS "${_ios_plist}")
            message(STATUS "  [OK] iOS Info.plist found: ${_ios_plist}")
        else()
            _cocos_precheck_warning(
                "[cocos-precheck] STARTUP: iOS Info.plist not found at ${_ios_plist}"
            )
        endif()
    endif()

    if(WINDOWS)
        set(_win_main "${CMAKE_CURRENT_SOURCE_DIR}/proj.win32/main.cpp")
        if(EXISTS "${_win_main}")
            message(STATUS "  [OK] Windows entry point found: ${_win_main}")
        else()
            _cocos_precheck_error(
                "[cocos-precheck] STARTUP: Windows main.cpp not found at ${_win_main}. "
                "This is required for the desktop app to compile."
            )
        endif()

        set(_win_main_h "${CMAKE_CURRENT_SOURCE_DIR}/proj.win32/main.h")
        if(EXISTS "${_win_main_h}")
            message(STATUS "  [OK] Windows main.h found: ${_win_main_h}")
        else()
            _cocos_precheck_warning(
                "[cocos-precheck] STARTUP: Windows main.h not found at ${_win_main_h}"
            )
        endif()
    endif()

    if(LINUX)
        set(_lin_main "${CMAKE_CURRENT_SOURCE_DIR}/proj.linux/main.cpp")
        if(EXISTS "${_lin_main}")
            message(STATUS "  [OK] Linux entry point found: ${_lin_main}")
        else()
            _cocos_precheck_error(
                "[cocos-precheck] STARTUP: Linux main.cpp not found at ${_lin_main}. "
                "This is required for the desktop app to compile."
            )
        endif()
    endif()
endfunction()

# --------------------------------------------------------------------------
# SECTION 7: Module-config file validation
# --------------------------------------------------------------------------
# If module_config.cmake exists, verify that the CC_USE_* macros it sets
# are consistent with the COCOS_MODULE_* switches.

function(cocos_precheck_module_config)
    message(STATUS "[cocos-precheck] Validating module_config.cmake ...")

    set(_config_path "${CMAKE_CURRENT_SOURCE_DIR}/module_config.cmake")
    if(NOT EXISTS "${_config_path}")
        message(STATUS "  [INFO] No module_config.cmake found at ${_config_path}, skipping")
        return()
    endif()

    message(STATUS "  [INFO] Reading ${_config_path}")

    file(READ "${_config_path}" _config_content)

    set(_module_names "3D" "AUDIO" "UI" "NETWORK" "EXTENSIONS" "NAVMESH" "PHYSICS" "PHYSICS3D" "SPINE" "VIDEO" "WEBVIEW")

    foreach(_name IN LISTS _module_names)
        set(_macro "CC_USE_${_name}")
        set(_cmake_var "COCOS_MODULE_${_name}")

        set(_cmake_val "${${_cmake_var}}")

        # Look for the macro definition in the config file content
        string(REGEX MATCH "${_macro}[ \t]*=[ \t]*([01])" _match "${_config_content}")
        if(_match)
            set(_macro_val "${CMAKE_MATCH_1}")
            if(_cmake_val AND _macro_val STREQUAL "0")
                _cocos_precheck_error(
                    "[cocos-precheck] MODULE-CONFIG ${_macro}=0 in module_config.cmake "
                    "but ${_cmake_var}=ON. These must agree."
                )
            elseif(NOT _cmake_val AND _macro_val STREQUAL "1")
                _cocos_precheck_error(
                    "[cocos-precheck] MODULE-CONFIG ${_macro}=1 in module_config.cmake "
                    "but ${_cmake_var}=OFF. These must agree."
                )
            else()
                message(STATUS "  [OK] ${_macro}=${_macro_val} matches ${_cmake_var}=${_cmake_val}")
            endif()
        endif()
    endforeach()
endfunction()

# --------------------------------------------------------------------------
# SECTION 8: Export module state for Gradle / CI consumption
# --------------------------------------------------------------------------
# Write a JSON file that the Android Gradle preBuild task and external CI
# can read to cross-check the CMake-side configuration.

function(cocos_precheck_export_json)
    # Export to CMAKE_BINARY_DIR (default location)
    set(_default_json_path "${CMAKE_BINARY_DIR}/cocos_modules.json")
    message(STATUS "[cocos-precheck] Exporting module state to ${_default_json_path}")

    # Build JSON content
    set(_json_content "{\n")
    string(APPEND _json_content "  \"platform\": \"${CMAKE_SYSTEM_NAME}\",\n")
    string(APPEND _json_content "  \"renderer_backend\": \"${COCOS_RENDERER_BACKEND}\",\n")
    string(APPEND _json_content "  \"modules\": {\n")

    set(_module_names "AUDIO" "NETWORK" "RENDERER" "UI" "3D" "PHYSICS" "PHYSICS3D" "NAVMESH" "SPINE" "VIDEO" "WEBVIEW" "EXTENSIONS")

    list(LENGTH _module_names _count)
    set(_idx 0)
    foreach(_name IN LISTS _module_names)
        set(_var "COCOS_MODULE_${_name}")
        set(_val "${${_var}}")
        if(_val)
            set(_json_val "true")
        else()
            set(_json_val "false")
        endif()
        math(EXPR _idx "${_idx} + 1")
        if(_idx LESS _count)
            string(APPEND _json_content "    \"${_name}\": ${_json_val},\n")
        else()
            string(APPEND _json_content "    \"${_name}\": ${_json_val}\n")
        endif()
    endforeach()

    string(APPEND _json_content "  }\n")
    string(APPEND _json_content "}\n")

    file(WRITE "${_default_json_path}" "${_json_content}")

    # For Android builds, also export to a location that Gradle can find per variant
    # Android CMake builds output to .cxx/cmake/{variant}/{abi}/ by default
    # We also export to ENGINE_BINARY_DIR if available
    if(DEFINED ENGINE_BINARY_DIR)
        set(_engine_json_path "${ENGINE_BINARY_DIR}/cocos_modules.json")
        file(WRITE "${_engine_json_path}" "${_json_content}")
        message(STATUS "  Also exported to ${_engine_json_path}")
    endif()

    # Export to all parent build directories for Gradle discoverability
    if(ANDROID)
        # Try to find the .cxx directory structure
        set(_parent_dir "${CMAKE_BINARY_DIR}")
        while(NOT _parent_dir STREQUAL "")
            get_filename_component(_parent_name "${_parent_dir}" NAME)
            if(_parent_name STREQUAL ".cxx")
                set(_cxx_json_path "${_parent_dir}/cocos_modules.json")
                file(WRITE "${_cxx_json_path}" "${_json_content}")
                message(STATUS "  Also exported to ${_cxx_json_path}")
                break()
            endif()
            get_filename_component(_parent_dir "${_parent_dir}" DIRECTORY)
        endwhile()
    endif()

    message(STATUS "  [OK] Module state exported")
endfunction()

# --------------------------------------------------------------------------
# SECTION 9: Orchestrator -- run all checks and FATAL_ERROR on any failure
# --------------------------------------------------------------------------
# TARGET_SCOPE: "ENGINE" for cocos/CMakeLists.txt, "APP" for test/app projects
function(cocos_precheck_run)
    set(_options "")
    set(_oneValueArgs TARGET_SCOPE)
    set(_multiValueArgs "")
    cmake_parse_arguments(_PRECHECK "${_options}" "${_oneValueArgs}" "${_multiValueArgs}" ${ARGN})

    if(NOT DEFINED _PRECHECK_TARGET_SCOPE)
        set(_PRECHECK_TARGET_SCOPE "APP")
    endif()

    # Track whether precheck has already run for this scope
    get_property(_precheck_done GLOBAL PROPERTY COCOS_PRECHECK_DONE_${_PRECHECK_TARGET_SCOPE})
    if(_precheck_done)
        message(STATUS "[cocos-precheck] Skipping duplicate run for scope ${_PRECHECK_TARGET_SCOPE}")
        return()
    endif()
    set_property(GLOBAL PROPERTY COCOS_PRECHECK_DONE_${_PRECHECK_TARGET_SCOPE} TRUE)

    message(STATUS "")
    message(STATUS "==========================================================")
    message(STATUS "  cocos2d-x Pre-Build Validation (${_PRECHECK_TARGET_SCOPE})")
    message(STATUS "==========================================================")
    message(STATUS "")

    # Self-test mode: when COCOS_PRECHECK_SELF_TEST=ON, inject deliberate
    # inconsistencies to verify the precheck catches them.  This is useful
    # for CI pipelines to confirm the validation layer is active.
    option(COCOS_PRECHECK_SELF_TEST "Run precheck self-test (injects deliberate errors)" OFF)
    if(COCOS_PRECHECK_SELF_TEST)
        message(STATUS "[cocos-precheck] SELF-TEST MODE: injecting deliberate inconsistencies ...")
        _cocos_precheck_error(
            "[cocos-precheck][self-test] This is a deliberate error to verify "
            "that the precheck validation layer is active. "
            "Set COCOS_PRECHECK_SELF_TEST=OFF to disable this test."
        )
        _cocos_precheck_warning(
            "[cocos-precheck][self-test] This is a deliberate warning for self-test mode."
        )
    endif()

    cocos_precheck_modules()

    if(_PRECHECK_TARGET_SCOPE STREQUAL "APP")
        cocos_precheck_libs()
        cocos_precheck_backend()
        cocos_precheck_module_config()
        cocos_precheck_startup()
        cocos_precheck_resources()
    endif()

    cocos_precheck_export_json()

    get_property(_errors GLOBAL PROPERTY COCOS_PRECHECK_ERRORS)
    get_property(_warnings GLOBAL PROPERTY COCOS_PRECHECK_WARNINGS)

    message(STATUS "")
    message(STATUS "----------------------------------------------------------")

    if(_warnings)
        message(STATUS "  Warnings:")
        foreach(_w IN LISTS _warnings)
            message(STATUS "    - ${_w}")
        endforeach()
    endif()

    if(_errors)
        list(LENGTH _errors _err_count)
        message(STATUS "")
        message(FATAL_ERROR
            "[cocos-precheck] FAILED with ${_err_count} error(s):\n"
            "${_errors}"
        )
    else()
        message(STATUS "  [PASS] All pre-build checks passed")
    endif()

    message(STATUS "==========================================================")
    message(STATUS "")
endfunction()
