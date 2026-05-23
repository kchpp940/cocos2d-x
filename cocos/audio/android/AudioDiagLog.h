/****************************************************************************
 Copyright (c) 2024 Xiamen Yaji Software Co., Ltd.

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

// Engineering-grade diagnostic tracing for the Android audio backend.
//
// Features
// ---------
//   * Compile-time gate via `CC_AUDIO_DIAG` (set in CMakeLists.txt or via
//     `target_compile_definitions`). When disabled the macros expand to
//     `(void)0`, so no code is emitted.
//   * Runtime category mask (`AudioDiag::setCategories`) so developers can
//     narrow the firehose to the subsystem(s) they care about without
//     recompiling. The default mask is `CATEGORY_ALL` when diag is enabled.
//   * Optional per-audioID filter (`AudioDiag::setTraceAudioID`). When set
//     to a value >= 0, only events tagged with that audioID are emitted;
//     events with `audioID == -1` (engine-wide) are always emitted.
//   * Structured output via `AUDIO_DIAG(cat, audioId, event, kv...)` which
//     emits a single `ALOGI` line of the form:
//         AUDIO_DIAG cat=<CAT> id=<id> ev=<EVENT> tid=<tid> key1=val1 key2=val2 ...
//     This makes it easy to pipe the output through `logcat` filters and
//     post-process with standard shell tools.
//
// Typical usage
// -------------
//     // In Application::applicationDidFinishLaunching (or JNI_OnLoad):
//     AudioDiag::setEnabled(true);
//     AudioDiag::setCategories(AudioDiag::CATEGORY_LIFECYCLE
//                              | AudioDiag::CATEGORY_PLAYER
//                              | AudioDiag::CATEGORY_RESOURCE);
//     AudioDiag::setTraceAudioID(42);   // only trace audioID 42, or -1 for all
//
//     // Inside instrumented code:
//     AUDIO_DIAG(CATEGORY_PLAYER, audioId, "play",
//                "url", url.c_str(), "loop", loop, "volume", volume);

#ifndef COCOS_AUDIO_ANDROID_AUDIO_DIAG_LOG_H
#define COCOS_AUDIO_ANDROID_AUDIO_DIAG_LOG_H

#include "audio/android/cutils/log.h"

#include <atomic>
#include <cstdarg>
#include <cstdint>
#include <cstdio>
#include <mutex>
#include <string>
#include <thread>
#include <vector>

#ifndef LOG_TAG
#define LOG_TAG "AudioDiag"
#endif

namespace cocos2d {
namespace audio_diag {

enum Category : uint32_t
{
    CATEGORY_NONE     = 0u,
    CATEGORY_ENGINE   = 1u << 0,  // AudioEngine / AudioEngineImpl lifecycle, stopAll, etc.
    CATEGORY_PLAYER   = 1u << 1,  // PcmAudioPlayer / UrlAudioPlayer state changes
    CATEGORY_OPENSLES = 1u << 2,  // OpenSL object creation, Realize, SetPlayState, Destroy
    CATEGORY_THREAD   = 1u << 3,  // thread entry/exit, callback routing, callerThread dispatch
    CATEGORY_RESOURCE = 1u << 4,  // PCM cache, decoder, asset fd, player recycle
    CATEGORY_FOCUS    = 1u << 5,  // audio focus events (background/foreground)
    CATEGORY_ALL      = 0xFFFFFFFFu
};

// Sentinal audioID meaning "trace every audio instance".
constexpr int kAllAudioIds = -1;

// Runtime configuration -----------------------------------------------------
inline std::atomic<bool>& enabled()
{
    static std::atomic<bool> v{true};
    return v;
}
inline std::atomic<uint32_t>& categories()
{
    static std::atomic<uint32_t> v{static_cast<uint32_t>(CATEGORY_ALL)};
    return v;
}
inline std::atomic<int>& traceAudioId()
{
    static std::atomic<int> v{kAllAudioIds};
    return v;
}
inline std::atomic<bool>& includeTid()
{
    static std::atomic<bool> v{true};
    return v;
}

// Helpers -------------------------------------------------------------------
inline const char* categoryName(uint32_t cat)
{
    switch (cat)
    {
        case CATEGORY_ENGINE:   return "ENGINE";
        case CATEGORY_PLAYER:   return "PLAYER";
        case CATEGORY_OPENSLES: return "OPENSLES";
        case CATEGORY_THREAD:   return "THREAD";
        case CATEGORY_RESOURCE: return "RESOURCE";
        case CATEGORY_FOCUS:    return "FOCUS";
        default:                return "OTHER";
    }
}

inline bool isCategoryEnabled(uint32_t cat)
{
    return enabled().load(std::memory_order_relaxed)
        && ((categories().load(std::memory_order_relaxed) & cat) != 0);
}

inline bool passesAudioIdFilter(int audioId)
{
    int filter = traceAudioId().load(std::memory_order_relaxed);
    if (filter < 0) return true;           // no filter
    if (audioId < 0) return true;          // engine-wide event, always emitted
    return filter == audioId;
}

// Varargs KV writer ---------------------------------------------------------
// Writes a flat "k1=v1 k2=v2 ..." string to `buf`.
// The arguments come in pairs: (const char* key, const char* value).
// `numPairs` is the number of pairs.
// Value types supported: (const char*), (int), (unsigned), (long), (long long),
// (float), (double), (bool), (const void*).
//
// The caller is responsible for passing correctly typed arguments. This is
// enforced by the `AUDIO_DIAG` macro family below via `audio_diag::kv(...)`.

struct KVBase
{
    const char* key;
    virtual void format(std::vector<char>& out) const = 0;
    virtual ~KVBase() = default;
};

template <typename T>
struct KV : KVBase
{
    T value;
    KV(const char* k, T v) { key = k; value = v; }
    void format(std::vector<char>& out) const override;
};

template <>
inline void KV<const char*>::format(std::vector<char>& out) const
{
    char buf[512];
    int n = snprintf(buf, sizeof(buf), " %s=%s", key, value ? value : "(null)");
    if (n > 0) out.insert(out.end(), buf, buf + n);
}

template <>
inline void KV<int>::format(std::vector<char>& out) const
{
    char buf[64];
    int n = snprintf(buf, sizeof(buf), " %s=%d", key, value);
    if (n > 0) out.insert(out.end(), buf, buf + n);
}

template <>
inline void KV<unsigned>::format(std::vector<char>& out) const
{
    char buf[64];
    int n = snprintf(buf, sizeof(buf), " %s=%u", key, value);
    if (n > 0) out.insert(out.end(), buf, buf + n);
}

template <>
inline void KV<long>::format(std::vector<char>& out) const
{
    char buf[64];
    int n = snprintf(buf, sizeof(buf), " %s=%ld", key, value);
    if (n > 0) out.insert(out.end(), buf, buf + n);
}

template <>
inline void KV<long long>::format(std::vector<char>& out) const
{
    char buf[64];
    int n = snprintf(buf, sizeof(buf), " %s=%lld", key, value);
    if (n > 0) out.insert(out.end(), buf, buf + n);
}

template <>
inline void KV<float>::format(std::vector<char>& out) const
{
    char buf[64];
    int n = snprintf(buf, sizeof(buf), " %s=%.3f", key, (double)value);
    if (n > 0) out.insert(out.end(), buf, buf + n);
}

template <>
inline void KV<double>::format(std::vector<char>& out) const
{
    char buf[64];
    int n = snprintf(buf, sizeof(buf), " %s=%.3f", key, value);
    if (n > 0) out.insert(out.end(), buf, buf + n);
}

template <>
inline void KV<bool>::format(std::vector<char>& out) const
{
    char buf[64];
    int n = snprintf(buf, sizeof(buf), " %s=%s", key, value ? "true" : "false");
    if (n > 0) out.insert(out.end(), buf, buf + n);
}

template <>
inline void KV<const void*>::format(std::vector<char>& out) const
{
    char buf[64];
    int n = snprintf(buf, sizeof(buf), " %s=%p", key, value);
    if (n > 0) out.insert(out.end(), buf, buf + n);
}

// Lightweight owner for a set of KV pairs used in the macro expansion.
struct KVList
{
    std::vector<KVBase*> items;

    KVList() = default;
    KVList(std::initializer_list<KVBase*> init) : items(init) {}

    KVList(const KVList&) = delete;
    KVList& operator=(const KVList&) = delete;

    KVList(KVList&& other) noexcept : items(std::move(other.items))
    {
        other.items.clear();
    }
    KVList& operator=(KVList&& other) noexcept
    {
        if (this != &other)
        {
            for (auto* p : items) delete p;
            items = std::move(other.items);
            other.items.clear();
        }
        return *this;
    }

    ~KVList()
    {
        for (auto* p : items) delete p;
    }

    template <typename T>
    KVList& add(const char* k, T v)
    {
        items.push_back(new KV<T>(k, v));
        return *this;
    }
};

// Core emitter --------------------------------------------------------------
inline void emit(uint32_t category, int audioId, const char* component,
                 const char* event, const KVList& kvs)
{
    std::vector<char> buffer;
    buffer.reserve(256);

    // Header: AUDIO_DIAG cat=<CAT> id=<id> comp=<COMP> ev=<EVENT> tid=<tid>
    char header[256];
    if (includeTid().load(std::memory_order_relaxed))
    {
        // Convert std::thread::id to a printable number via hash.
        std::hash<std::thread::id> hasher;
        size_t tidHash = hasher(std::this_thread::get_id());
        int n = snprintf(header, sizeof(header),
                         "AUDIO_DIAG cat=%s id=%d comp=%s ev=%s tid=%zx",
                         categoryName(category), audioId,
                         component ? component : "-",
                         event ? event : "-",
                         static_cast<unsigned>(tidHash & 0xFFFFFFu));
        if (n > 0) buffer.insert(buffer.end(), header, header + n);
    }
    else
    {
        int n = snprintf(header, sizeof(header),
                         "AUDIO_DIAG cat=%s id=%d comp=%s ev=%s",
                         categoryName(category), audioId,
                         component ? component : "-",
                         event ? event : "-");
        if (n > 0) buffer.insert(buffer.end(), header, header + n);
    }

    for (const auto* item : kvs.items)
    {
        if (item) item->format(buffer);
    }

    // Ensure NUL-terminated c-string for ALOG.
    if (buffer.empty() || buffer.back() != '\0')
    {
        buffer.push_back('\0');
    }

    ALOGI("%s", buffer.data());
}

// Public API for runtime configuration -------------------------------------
struct AudioDiag
{
    static void setEnabled(bool v) { enabled().store(v, std::memory_order_relaxed); }
    static bool isEnabled()       { return enabled().load(std::memory_order_relaxed); }

    static void setCategories(uint32_t mask) { categories().store(mask, std::memory_order_relaxed); }
    static uint32_t getCategories()         { return categories().load(std::memory_order_relaxed); }

    // Pass `kAllAudioIds` (-1) to disable the per-audioID filter.
    static void setTraceAudioID(int id) { traceAudioId().store(id, std::memory_order_relaxed); }
    static int  getTraceAudioID()       { return traceAudioId().load(std::memory_order_relaxed); }

    static void setIncludeThreadId(bool v) { includeTid().store(v, std::memory_order_relaxed); }
};

} // namespace audio_diag
} // namespace cocos2d

// ---------------------------------------------------------------------------
// Macro layer.
//
// All macros are guarded by `CC_AUDIO_DIAG`. When the macro is undefined the
// expansion is `(void)0`, ensuring zero overhead in release builds.
//
// AUDIO_DIAG(cat, audioId, comp, ev, kvs)
//   Emit a single structured line. `kvs` must be a `cocos2d::audio_diag::KVList`
//   expression (see AUDIO_KV / AUDIO_KV_END helpers below).
//
// AUDIO_KV(key, value)
//   Produce the start of a KVList chain. `value` may be: const char*, int,
//   unsigned, long, long long, float, double, bool, const void*.
//
// AUDIO_KV_ADD(list, key, value)
//   Append a single KV to an existing chain.
//
// Example:
//     AUDIO_DIAG(CATEGORY_PLAYER, audioId, "PcmAudioPlayer", "play",
//                AUDIO_KV("url", url.c_str())
//                    .add("loop", loop)
//                    .add("volume", volume));
// ---------------------------------------------------------------------------
#if defined(CC_AUDIO_DIAG)

#define AUDIO_DIAG(cat, audioId, comp, ev, kvs) \
    do { \
        if (::cocos2d::audio_diag::isCategoryEnabled(::cocos2d::audio_diag::cat) \
            && ::cocos2d::audio_diag::passesAudioIdFilter(audioId)) { \
            ::cocos2d::audio_diag::emit( \
                ::cocos2d::audio_diag::cat, (audioId), (comp), (ev), (kvs)); \
        } \
    } while (0)

#define AUDIO_KV(key, value) \
    ::cocos2d::audio_diag::KVList().add((key), (value))

#else

#define AUDIO_DIAG(cat, audioId, comp, ev, kvs) ((void)0)
#define AUDIO_KV(key, value)                   ::cocos2d::audio_diag::KVList()

#endif // CC_AUDIO_DIAG

// Shorthand names: bring category constants and `AudioDiag` config handle into
// the `cocos2d` namespace so callers can write `CATEGORY_PLAYER` and
// `AudioDiag::setEnabled(true)` without additional qualifications.
namespace cocos2d {

using audio_diag::AudioDiag;
using audio_diag::Category;

using audio_diag::CATEGORY_NONE;
using audio_diag::CATEGORY_ENGINE;
using audio_diag::CATEGORY_PLAYER;
using audio_diag::CATEGORY_OPENSLES;
using audio_diag::CATEGORY_THREAD;
using audio_diag::CATEGORY_RESOURCE;
using audio_diag::CATEGORY_FOCUS;
using audio_diag::CATEGORY_ALL;
using audio_diag::kAllAudioIds;

} // namespace cocos2d

#endif // COCOS_AUDIO_ANDROID_AUDIO_DIAG_LOG_H
