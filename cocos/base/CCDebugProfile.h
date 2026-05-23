/****************************************************************************
Copyright (c) 2024 cocos2d-x.org

http://www.cocos2d-x.org

Permission is hereby granted, free of charge, to any person obtaining a copy
of this software and associated documentation files (the "Software"), to deal
in the Software without restriction, including without limitation the rights
to use, copy, modify, merge, publish, distribute, sublicense, and/or sell
copies of the Software, and to permit persons to whom the Software is
furnished to do so, subject to the following conditions:

The above copyright notice and this permission notice shall be included in
all copies or substantial portions of the Software.

THE SOFTWARE IS PROVIDED "AS IS", WITHOUT WARRANTY OF ANY KIND, EXPRESS OR
IMPLIED, INCLUDING BUT NOT LIMITED TO THE WARRANTIES OF MERCHANTABILITY,
FITNESS FOR A PARTICULAR PURPOSE AND NONINFRINGEMENT. IN NO EVENT SHALL THE
AUTHORS OR COPYRIGHT HOLDERS BE LIABLE FOR ANY CLAIM, DAMAGES OR OTHER
LIABILITY, WHETHER IN AN ACTION OF CONTRACT, TORT OR OTHERWISE, ARISING FROM,
OUT OF OR IN CONNECTION WITH THE SOFTWARE OR THE USE OR OTHER DEALINGS IN
THE SOFTWARE.
****************************************************************************/

/**
 * @file
 * Unified debug profile for the cocos2d-x engine.
 *
 * Historically, engine debug switches were scattered across:
 *   - `COCOS2D_DEBUG`  defined by CMake / Android.mk per-platform
 *   - `CC_ENABLE_PROFILERS`, `CC_NODE_DEBUG_VERIFY_EVENT_LISTENERS`
 *     and many `CC_*_DEBUG_DRAW` macros defined in `ccConfig.h`
 *   - Renderer stats (`_drawnBatches`, `_drawnVertices`) always on
 *   - Texture tracker (`CCTextureTracker`) enabled at runtime
 *   - Scheduler / EventDispatcher verbose logging guarded by `COCOS2D_DEBUG`
 *   - Platform log macros (`CCLOG*`) defined in `CCPlatformMacros.h`
 *
 * This header consolidates all of the above under a single master switch
 * `CC_DEBUG_PROFILE`.  Four predefined profiles are available:
 *
 *   CC_DEBUG_PROFILE_OFF       (0)  Everything off (Release builds).
 *   CC_DEBUG_PROFILE_ERRORS    (1)  Only asserts + error/warning logs.
 *   CC_DEBUG_PROFILE_BASIC     (2)  As above + info logs + render stats.
 *   CC_DEBUG_PROFILE_VERBOSE   (3)  Everything on (profilers, tracker,
 *                                   scheduler timing, event log).
 *
 * Users can either:
 *   1. Define `CC_DEBUG_PROFILE` globally (e.g. in CMake with
 *      `target_compile_definitions(... PUBLIC CC_DEBUG_PROFILE=2)`),
 *      which will set every sub-switch accordingly, or
 *   2. Define individual sub-switches (`CC_DEBUG_PROFILERS_ENABLED`, ...)
 *      AFTER including this header to override single features.
 *
 * The legacy `COCOS2D_DEBUG` macro is derived from the chosen profile so
 * that existing code keeps working; it is also still overridable.
 */

#ifndef CC_DEBUG_PROFILE_H
#define CC_DEBUG_PROFILE_H

#include "platform/CCPlatformConfig.h"
#define CC_DEBUG_PROFILE_OFF     0
#define CC_DEBUG_PROFILE_ERRORS  1
#define CC_DEBUG_PROFILE_BASIC   2
#define CC_DEBUG_PROFILE_VERBOSE 3

#ifndef CC_DEBUG_PROFILE
  #if defined(COCOS2D_DEBUG) && COCOS2D_DEBUG > 0
    #define CC_DEBUG_PROFILE CC_DEBUG_PROFILE_BASIC
  #else
    #define CC_DEBUG_PROFILE CC_DEBUG_PROFILE_OFF
  #endif
#endif

#ifndef CC_DEBUG_ASSERT_ENABLED
  #if CC_DEBUG_PROFILE >= CC_DEBUG_PROFILE_ERRORS
    #define CC_DEBUG_ASSERT_ENABLED 1
  #else
    #define CC_DEBUG_ASSERT_ENABLED 0
  #endif
#endif

#ifndef CC_DEBUG_LOG_ENABLED
  #if CC_DEBUG_PROFILE >= CC_DEBUG_PROFILE_BASIC
    #define CC_DEBUG_LOG_ENABLED 1
  #else
    #define CC_DEBUG_LOG_ENABLED 0
  #endif
#endif

#ifndef CC_DEBUG_LOG_INFO_ENABLED
  #if CC_DEBUG_PROFILE >= CC_DEBUG_PROFILE_VERBOSE
    #define CC_DEBUG_LOG_INFO_ENABLED 1
  #else
    #define CC_DEBUG_LOG_INFO_ENABLED 0
  #endif
#endif

#ifndef CC_DEBUG_RENDER_STATS_ENABLED
  #if CC_DEBUG_PROFILE >= CC_DEBUG_PROFILE_BASIC
    #define CC_DEBUG_RENDER_STATS_ENABLED 1
  #else
    #define CC_DEBUG_RENDER_STATS_ENABLED 0
  #endif
#endif

#ifndef CC_DEBUG_TEXTURE_TRACKER_ENABLED
  #if CC_DEBUG_PROFILE >= CC_DEBUG_PROFILE_VERBOSE
    #define CC_DEBUG_TEXTURE_TRACKER_ENABLED 1
  #else
    #define CC_DEBUG_TEXTURE_TRACKER_ENABLED 0
  #endif
#endif

#ifndef CC_DEBUG_EVENT_LOG_ENABLED
  #if CC_DEBUG_PROFILE >= CC_DEBUG_PROFILE_VERBOSE
    #define CC_DEBUG_EVENT_LOG_ENABLED 1
  #else
    #define CC_DEBUG_EVENT_LOG_ENABLED 0
  #endif
#endif

#ifndef CC_DEBUG_SCHEDULER_TIMING_ENABLED
  #if CC_DEBUG_PROFILE >= CC_DEBUG_PROFILE_VERBOSE
    #define CC_DEBUG_SCHEDULER_TIMING_ENABLED 1
  #else
    #define CC_DEBUG_SCHEDULER_TIMING_ENABLED 0
  #endif
#endif

#ifndef CC_DEBUG_PROFILERS_ENABLED
  #if CC_DEBUG_PROFILE >= CC_DEBUG_PROFILE_VERBOSE
    #define CC_DEBUG_PROFILERS_ENABLED 1
  #else
    #define CC_DEBUG_PROFILERS_ENABLED 0
  #endif
#endif

#ifndef CC_DEBUG_PLATFORM_LOG_ENABLED
  #if CC_DEBUG_PROFILE >= CC_DEBUG_PROFILE_BASIC
    #define CC_DEBUG_PLATFORM_LOG_ENABLED 1
  #else
    #define CC_DEBUG_PLATFORM_LOG_ENABLED 0
  #endif
#endif

#ifndef COCOS2D_DEBUG
  #if CC_DEBUG_PROFILE >= CC_DEBUG_PROFILE_VERBOSE
    #define COCOS2D_DEBUG 2
  #elif CC_DEBUG_PROFILE >= CC_DEBUG_PROFILE_BASIC
    #define COCOS2D_DEBUG 1
  #else
    #define COCOS2D_DEBUG 0
  #endif
#endif

#endif
