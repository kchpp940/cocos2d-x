/****************************************************************************
Copyright (c) 2016 Chukong Technologies Inc.
Copyright (c) 2017-2018 Xiamen Yaji Software Co., Ltd.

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

#define LOG_TAG "UrlAudioPlayer"

#include "audio/android/UrlAudioPlayer.h"
#include "audio/android/ICallerThreadUtils.h"
#include "audio/android/AudioDiagLog.h"

#include <math.h>
#include <algorithm> // for std::find

namespace {

std::mutex __playerContainerMutex;
std::vector<cocos2d::UrlAudioPlayer*> __playerContainer;
std::once_flag __onceFlag;

}

namespace cocos2d {

class SLUrlAudioPlayerCallbackProxy
{
public:
    static void playEventCallback(SLPlayItf caller, void *context, SLuint32 playEvent)
    {
        UrlAudioPlayer *thiz = (UrlAudioPlayer *) context;
        AUDIO_DIAG(CATEGORY_THREAD, thiz ? thiz->getId() : -1, "UrlAudioPlayer", "sl_play_event_callback",
                   AUDIO_KV("playEvent", static_cast<unsigned>(playEvent))
                   .add("player", static_cast<const void*>(thiz)));
        // We must use a mutex for the whole block of the following function invocation.
        std::lock_guard<std::mutex> lk(__playerContainerMutex);
        auto iter = std::find(__playerContainer.begin(), __playerContainer.end(), thiz);
        if (iter != __playerContainer.end())
        {
            thiz->playEventCallback(caller, playEvent);
        }
        else
        {
            AUDIO_DIAG(CATEGORY_THREAD, thiz ? thiz->getId() : -1, "UrlAudioPlayer", "sl_play_event_callback_ignored",
                       AUDIO_KV("reason", "player_not_in_container"));
        }
    }
};

UrlAudioPlayer::UrlAudioPlayer(SLEngineItf engineItf, SLObjectItf outputMixObject, ICallerThreadUtils* callerThreadUtils)
        : _engineItf(engineItf), _outputMixObj(outputMixObject),
          _callerThreadUtils(callerThreadUtils), _id(-1), _assetFd(nullptr),
          _playObj(nullptr), _playItf(nullptr), _seekItf(nullptr), _volumeItf(nullptr),
          _volume(0.0f), _duration(0.0f), _isLoop(false), _isAudioFocus(true), _state(State::INVALID),
          _playEventCallback(nullptr), _isDestroyed(std::make_shared<bool>(false))
{
    std::call_once(__onceFlag, [](){
        __playerContainer.reserve(10);
    });

    __playerContainerMutex.lock();
    __playerContainer.push_back(this);
    ALOGV("Current UrlAudioPlayer instance count: %d", (int)__playerContainer.size());
    AUDIO_DIAG(CATEGORY_PLAYER, _id, "UrlAudioPlayer", "ctor",
               AUDIO_KV("this", static_cast<const void*>(this))
               .add("engineItf", static_cast<const void*>(engineItf))
               .add("outputMixObj", static_cast<const void*>(outputMixObject))
               .add("containerSize", static_cast<int>(__playerContainer.size())));
    __playerContainerMutex.unlock();

    _callerThreadId = callerThreadUtils->getCallerThreadId();
}

UrlAudioPlayer::~UrlAudioPlayer()
{
    ALOGV("~UrlAudioPlayer(): %p", this);
    AUDIO_DIAG(CATEGORY_PLAYER, _id, "UrlAudioPlayer", "dtor",
               AUDIO_KV("this", static_cast<const void*>(this))
               .add("url", _url.c_str())
               .add("state", static_cast<int>(_state))
               .add("isDestroyed", *_isDestroyed));

    __playerContainerMutex.lock();

    auto iter = std::find(__playerContainer.begin(), __playerContainer.end(), this);
    if (iter != __playerContainer.end())
    {
        __playerContainer.erase(iter);
    }

    __playerContainerMutex.unlock();
}

void UrlAudioPlayer::playEventCallback(SLPlayItf caller, SLuint32 playEvent)
{
    // Note that it's on sub thread, please don't invoke OpenSLES API on sub thread
    if (playEvent == SL_PLAYEVENT_HEADATEND)
    {
        std::shared_ptr<bool> isDestroyed = _isDestroyed;

        AUDIO_DIAG(CATEGORY_THREAD, _id, "UrlAudioPlayer", "head_at_end",
                   AUDIO_KV("this", static_cast<const void*>(this))
                   .add("state", static_cast<int>(_state))
                   .add("isLoop", _isLoop)
                   .add("sameAsCaller", static_cast<bool>(_callerThreadId == std::this_thread::get_id())));

        auto func = [this, isDestroyed](){
            // If it was destroyed, just return.
            if (*isDestroyed)
            {
                ALOGV("The UrlAudioPlayer (%p) was destroyed!", this);
                AUDIO_DIAG(CATEGORY_THREAD, _id, "UrlAudioPlayer", "head_at_end_skip_destroyed",
                           AUDIO_KV("this", static_cast<const void*>(this)));
                return;
            }

            //Note that It's in the caller's thread (Cocos Thread)
            // If state is already stopped, ignore the play over event.

            if (_state == State::STOPPED)
            {
                AUDIO_DIAG(CATEGORY_THREAD, _id, "UrlAudioPlayer", "head_at_end_skip_stopped",
                           AUDIO_KV("this", static_cast<const void*>(this)));
                return;
            }

            //fix issue#8965:AudioEngine can't looping audio on Android 2.3.x
            if (isLoop())
            {
                AUDIO_DIAG(CATEGORY_THREAD, _id, "UrlAudioPlayer", "head_at_end_loop_restart",
                           AUDIO_KV("this", static_cast<const void*>(this)));
                play();
            }
            else
            {
                setState(State::OVER);
                AUDIO_DIAG(CATEGORY_THREAD, _id, "UrlAudioPlayer", "head_at_end_fire_OVER",
                           AUDIO_KV("this", static_cast<const void*>(this))
                           .add("hasCallback", static_cast<bool>(_playEventCallback != nullptr)));
                if (_playEventCallback != nullptr)
                {
                    _playEventCallback(State::OVER);
                }

                ALOGV("UrlAudioPlayer (%p) played over, destroy self ...", this);
                destroy();
                delete this;
            }
        };

        if (_callerThreadId == std::this_thread::get_id())
        {
            func();
        }
        else
        {
            _callerThreadUtils->performFunctionInCallerThread(func);
        }
    }
}

void UrlAudioPlayer::setPlayEventCallback(const PlayEventCallback &playEventCallback)
{
    _playEventCallback = playEventCallback;
}

void UrlAudioPlayer::stop()
{
    ALOGV("UrlAudioPlayer::stop (%p, %d)", this, getId());
    AUDIO_DIAG(CATEGORY_PLAYER, _id, "UrlAudioPlayer", "stop",
               AUDIO_KV("this", static_cast<const void*>(this))
               .add("url", _url.c_str())
               .add("state", static_cast<int>(_state))
               .add("isDestroyed", *_isDestroyed));
    SLresult r = (*_playItf)->SetPlayState(_playItf, SL_PLAYSTATE_STOPPED);
    if (r != SL_RESULT_SUCCESS)
    {
        ALOGE("UrlAudioPlayer::stop failed, result=%d", (int)r);
        AUDIO_DIAG(CATEGORY_OPENSLES, _id, "UrlAudioPlayer", "sl_set_play_state_fail",
                   AUDIO_KV("op", "SetPlayState_STOPPED")
                   .add("result", static_cast<long>(r)));
    }

    if (_state == State::PLAYING || _state == State::PAUSED)
    {
        setLoop(false);
        setState(State::STOPPED);

        AUDIO_DIAG(CATEGORY_THREAD, _id, "UrlAudioPlayer", "stop_fire_STOPPED",
                   AUDIO_KV("hasCallback", static_cast<bool>(_playEventCallback != nullptr)));
        if (_playEventCallback != nullptr)
        {
            _playEventCallback(State::STOPPED);
        }

        destroy();
        delete this;
    }
    else
    {
        ALOGW("UrlAudioPlayer (%p, state:%d) isn't playing or paused, could not invoke stop!", this, static_cast<int>(_state));
        AUDIO_DIAG(CATEGORY_PLAYER, _id, "UrlAudioPlayer", "stop_ignored",
                   AUDIO_KV("state", static_cast<int>(_state)));
    }
}

void UrlAudioPlayer::pause()
{
    if (_state == State::PLAYING)
    {
        SLresult r = (*_playItf)->SetPlayState(_playItf, SL_PLAYSTATE_PAUSED);
        if (r != SL_RESULT_SUCCESS)
        {
            ALOGE("UrlAudioPlayer::pause failed, result=%d", (int)r);
            AUDIO_DIAG(CATEGORY_OPENSLES, _id, "UrlAudioPlayer", "sl_set_play_state_fail",
                       AUDIO_KV("op", "SetPlayState_PAUSED")
                       .add("result", static_cast<long>(r)));
        }
        setState(State::PAUSED);
        AUDIO_DIAG(CATEGORY_PLAYER, _id, "UrlAudioPlayer", "pause",
                   AUDIO_KV("this", static_cast<const void*>(this))
                   .add("url", _url.c_str()));
    }
    else
    {
        ALOGW("UrlAudioPlayer (%p, state:%d) isn't playing, could not invoke pause!", this, static_cast<int>(_state));
        AUDIO_DIAG(CATEGORY_PLAYER, _id, "UrlAudioPlayer", "pause_ignored",
                   AUDIO_KV("state", static_cast<int>(_state)));
    }
}

void UrlAudioPlayer::resume()
{
    if (_state == State::PAUSED)
    {
        SLresult r = (*_playItf)->SetPlayState(_playItf, SL_PLAYSTATE_PLAYING);
        if (r != SL_RESULT_SUCCESS)
        {
            ALOGE("UrlAudioPlayer::resume failed, result=%d", (int)r);
            AUDIO_DIAG(CATEGORY_OPENSLES, _id, "UrlAudioPlayer", "sl_set_play_state_fail",
                       AUDIO_KV("op", "SetPlayState_PLAYING")
                       .add("result", static_cast<long>(r)));
        }
        setState(State::PLAYING);
        AUDIO_DIAG(CATEGORY_PLAYER, _id, "UrlAudioPlayer", "resume",
                   AUDIO_KV("this", static_cast<const void*>(this))
                   .add("url", _url.c_str()));
    }
    else
    {
        ALOGW("UrlAudioPlayer (%p, state:%d) isn't paused, could not invoke resume!", this, static_cast<int>(_state));
        AUDIO_DIAG(CATEGORY_PLAYER, _id, "UrlAudioPlayer", "resume_ignored",
                   AUDIO_KV("state", static_cast<int>(_state)));
    }
}

void UrlAudioPlayer::play()
{
    if (_state == State::INITIALIZED || _state == State::PAUSED)
    {
        SLresult r = (*_playItf)->SetPlayState(_playItf, SL_PLAYSTATE_PLAYING);
        if (r != SL_RESULT_SUCCESS)
        {
            ALOGE("UrlAudioPlayer::play failed, result=%d", (int)r);
            AUDIO_DIAG(CATEGORY_OPENSLES, _id, "UrlAudioPlayer", "sl_set_play_state_fail",
                       AUDIO_KV("op", "SetPlayState_PLAYING")
                       .add("result", static_cast<long>(r)));
        }
        setState(State::PLAYING);
        AUDIO_DIAG(CATEGORY_PLAYER, _id, "UrlAudioPlayer", "play",
                   AUDIO_KV("this", static_cast<const void*>(this))
                   .add("url", _url.c_str())
                   .add("isLoop", _isLoop)
                   .add("volume", _volume));
    }
    else
    {
        ALOGW("UrlAudioPlayer (%p, state:%d) isn't paused or initialized, could not invoke play!", this, static_cast<int>(_state));
        AUDIO_DIAG(CATEGORY_PLAYER, _id, "UrlAudioPlayer", "play_ignored",
                   AUDIO_KV("state", static_cast<int>(_state)));
    }
}

void UrlAudioPlayer::setVolumeToSLPlayer(float volume)
{
    int dbVolume = 2000 * log10(volume);
    if (dbVolume < SL_MILLIBEL_MIN)
    {
        dbVolume = SL_MILLIBEL_MIN;
    }
    SLresult r = (*_volumeItf)->SetVolumeLevel(_volumeItf, dbVolume);
    SL_RETURN_IF_FAILED(r, "UrlAudioPlayer::setVolumeToSLPlayer %d failed", dbVolume);
}

void UrlAudioPlayer::setVolume(float volume)
{
    _volume = volume;
    if (_isAudioFocus)
    {
        setVolumeToSLPlayer(_volume);
    }
}

float UrlAudioPlayer::getVolume() const
{
    return _volume;
}

void UrlAudioPlayer::setAudioFocus(bool isFocus)
{
    _isAudioFocus = isFocus;
    float volume = _isAudioFocus ? _volume : 0.0f;
    setVolumeToSLPlayer(volume);
}

float UrlAudioPlayer::getDuration() const
{
    if (_duration > 0)
    {
        return _duration;
    }

    SLmillisecond duration;
    SLresult r = (*_playItf)->GetDuration(_playItf, &duration);
    SL_RETURN_VAL_IF_FAILED(r, 0.0f, "UrlAudioPlayer::getDuration failed");

    if (duration == SL_TIME_UNKNOWN)
    {
        return -1.0f;
    }
    else
    {
        const_cast<UrlAudioPlayer *>(this)->_duration = duration / 1000.0f;

        if (_duration <= 0)
        {
            return -1.0f;
        }
    }
    return _duration;
}

float UrlAudioPlayer::getPosition() const
{
    SLmillisecond millisecond;
    SLresult r = (*_playItf)->GetPosition(_playItf, &millisecond);
    SL_RETURN_VAL_IF_FAILED(r, 0.0f, "UrlAudioPlayer::getPosition failed");
    return millisecond / 1000.0f;
}

bool UrlAudioPlayer::setPosition(float pos)
{
    SLmillisecond millisecond = 1000.0f * pos;
    SLresult r = (*_seekItf)->SetPosition(_seekItf, millisecond, SL_SEEKMODE_ACCURATE);
    SL_RETURN_VAL_IF_FAILED(r, false, "UrlAudioPlayer::setPosition %f failed", pos);
    return true;
}

bool UrlAudioPlayer::prepare(const std::string &url, SLuint32 locatorType, std::shared_ptr<AssetFd> assetFd, int start,
                             int length)
{
    _url = url;
    _assetFd = assetFd;

    const char* locatorTypeStr= "UNKNOWN";
    if (locatorType == SL_DATALOCATOR_ANDROIDFD)
        locatorTypeStr = "SL_DATALOCATOR_ANDROIDFD";
    else if (locatorType == SL_DATALOCATOR_URI)
        locatorTypeStr = "SL_DATALOCATOR_URI";
    else
    {
        ALOGE("Oops, invalid locatorType: %d", (int)locatorType);
        AUDIO_DIAG(CATEGORY_OPENSLES, _id, "UrlAudioPlayer", "prepare_abort",
                   AUDIO_KV("reason", "invalid_locator_type")
                   .add("locatorType", static_cast<unsigned>(locatorType))
                   .add("url", url.c_str()));
        return false;
    }

    ALOGV("UrlAudioPlayer::prepare: %s, %s, %d, %d, %d", _url.c_str(), locatorTypeStr, _assetFd->getFd(), start,
         length);
    AUDIO_DIAG(CATEGORY_OPENSLES, _id, "UrlAudioPlayer", "prepare_begin",
               AUDIO_KV("this", static_cast<const void*>(this))
               .add("url", url.c_str())
               .add("locatorType", locatorTypeStr)
               .add("fd", assetFd ? assetFd->getFd() : -1)
               .add("start", start)
               .add("length", length));
    SLDataSource audioSrc;

    SLDataFormat_MIME formatMime = {SL_DATAFORMAT_MIME, nullptr, SL_CONTAINERTYPE_UNSPECIFIED};
    audioSrc.pFormat = &formatMime;

    //Note: locFd & locUri should be outside of the following if/else block
    // Although locFd & locUri are only used inside if/else block, its lifecycle
    // will be destroyed right after '}' block. And since we pass a pointer to
    // 'audioSrc.pLocator=&locFd/&locUri', pLocator will point to an invalid address
    // while invoking Engine::createAudioPlayer interface. So be care of change the position
    // of these two variables.
    SLDataLocator_AndroidFD locFd;
    SLDataLocator_URI locUri;

    if (locatorType == SL_DATALOCATOR_ANDROIDFD)
    {
        locFd = {locatorType, _assetFd->getFd(), start, length};
        audioSrc.pLocator = &locFd;
    }
    else if (locatorType == SL_DATALOCATOR_URI)
    {
        locUri = {locatorType, (SLchar *) _url.c_str()};
        audioSrc.pLocator = &locUri;
        ALOGV("locUri: locatorType: %d", (int)locUri.locatorType);
    }

    // configure audio sink
    SLDataLocator_OutputMix locOutmix = {SL_DATALOCATOR_OUTPUTMIX, _outputMixObj};
    SLDataSink audioSnk = {&locOutmix, nullptr};

    // create audio player
    const SLInterfaceID ids[3] = {SL_IID_SEEK, SL_IID_PREFETCHSTATUS, SL_IID_VOLUME};
    const SLboolean req[3] = {SL_BOOLEAN_TRUE, SL_BOOLEAN_TRUE, SL_BOOLEAN_TRUE};

    SLresult result = (*_engineItf)->CreateAudioPlayer(_engineItf, &_playObj, &audioSrc, &audioSnk,
                                                       3, ids, req);
    if (result != SL_RESULT_SUCCESS)
    {
        ALOGE("CreateAudioPlayer failed, result=%d", (int)result);
        AUDIO_DIAG(CATEGORY_OPENSLES, _id, "UrlAudioPlayer", "create_audio_player_fail",
                   AUDIO_KV("result", static_cast<long>(result))
                   .add("url", url.c_str()));
        return false;
    }

    // realize the player
    result = (*_playObj)->Realize(_playObj, SL_BOOLEAN_FALSE);
    if (result != SL_RESULT_SUCCESS)
    {
        ALOGE("Realize failed, result=%d", (int)result);
        AUDIO_DIAG(CATEGORY_OPENSLES, _id, "UrlAudioPlayer", "realize_fail",
                   AUDIO_KV("result", static_cast<long>(result)));
        return false;
    }

    // get the play interface
    result = (*_playObj)->GetInterface(_playObj, SL_IID_PLAY, &_playItf);
    if (result != SL_RESULT_SUCCESS)
    {
        ALOGE("GetInterface SL_IID_PLAY failed, result=%d", (int)result);
        AUDIO_DIAG(CATEGORY_OPENSLES, _id, "UrlAudioPlayer", "get_play_iface_fail",
                   AUDIO_KV("result", static_cast<long>(result)));
        return false;
    }

    // get the seek interface
    result = (*_playObj)->GetInterface(_playObj, SL_IID_SEEK, &_seekItf);
    if (result != SL_RESULT_SUCCESS)
    {
        ALOGE("GetInterface SL_IID_SEEK failed, result=%d", (int)result);
        AUDIO_DIAG(CATEGORY_OPENSLES, _id, "UrlAudioPlayer", "get_seek_iface_fail",
                   AUDIO_KV("result", static_cast<long>(result)));
        return false;
    }

    // get the volume interface
    result = (*_playObj)->GetInterface(_playObj, SL_IID_VOLUME, &_volumeItf);
    if (result != SL_RESULT_SUCCESS)
    {
        ALOGE("GetInterface SL_IID_VOLUME failed, result=%d", (int)result);
        AUDIO_DIAG(CATEGORY_OPENSLES, _id, "UrlAudioPlayer", "get_volume_iface_fail",
                   AUDIO_KV("result", static_cast<long>(result)));
        return false;
    }

    result = (*_playItf)->RegisterCallback(_playItf,
                                           SLUrlAudioPlayerCallbackProxy::playEventCallback, this);
    if (result != SL_RESULT_SUCCESS)
    {
        ALOGE("RegisterCallback failed, result=%d", (int)result);
        AUDIO_DIAG(CATEGORY_OPENSLES, _id, "UrlAudioPlayer", "register_callback_fail",
                   AUDIO_KV("result", static_cast<long>(result)));
        return false;
    }

    result = (*_playItf)->SetCallbackEventsMask(_playItf, SL_PLAYEVENT_HEADATEND);
    if (result != SL_RESULT_SUCCESS)
    {
        ALOGE("SetCallbackEventsMask SL_PLAYEVENT_HEADATEND failed, result=%d", (int)result);
        AUDIO_DIAG(CATEGORY_OPENSLES, _id, "UrlAudioPlayer", "set_callback_mask_fail",
                   AUDIO_KV("result", static_cast<long>(result)));
        return false;
    }

    setState(State::INITIALIZED);

    setVolume(1.0f);

    AUDIO_DIAG(CATEGORY_OPENSLES, _id, "UrlAudioPlayer", "prepare_ok",
               AUDIO_KV("playObj", static_cast<const void*>(_playObj))
               .add("playItf", static_cast<const void*>(_playItf)));

    return true;
}

void UrlAudioPlayer::rewind()
{
// Not supported currently. since cocos audio engine will new -> prepare -> play again.
}

void UrlAudioPlayer::setLoop(bool isLoop)
{
    _isLoop = isLoop;

    SLboolean loopEnable = _isLoop ? SL_BOOLEAN_TRUE : SL_BOOLEAN_FALSE;
    SLresult r = (*_seekItf)->SetLoop(_seekItf, loopEnable, 0, SL_TIME_UNKNOWN);
    SL_RETURN_IF_FAILED(r, "UrlAudioPlayer::setLoop %d failed", _isLoop ? 1 : 0);
}

bool UrlAudioPlayer::isLoop() const
{
    return _isLoop;
}

void UrlAudioPlayer::stopAll()
{
    AUDIO_DIAG(CATEGORY_ENGINE, -1, "UrlAudioPlayer", "stopAll_begin",
               AUDIO_KV("containerSize", static_cast<int>(__playerContainer.size())));
    // To avoid break the for loop, we need to copy a new map
    __playerContainerMutex.lock();
    auto temp = __playerContainer;
    __playerContainerMutex.unlock();

    for (auto&& player : temp)
    {
        AUDIO_DIAG(CATEGORY_ENGINE, player ? player->getId() : -1, "UrlAudioPlayer", "stopAll_one",
                   AUDIO_KV("player", static_cast<const void*>(player)));
        player->stop();
    }
    AUDIO_DIAG(CATEGORY_ENGINE, -1, "UrlAudioPlayer", "stopAll_end",
               AUDIO_KV("containerSizeAfter", static_cast<int>(__playerContainer.size())));
}

void UrlAudioPlayer::destroy()
{
    if (!*_isDestroyed)
    {
        *_isDestroyed = true;
        ALOGV("UrlAudioPlayer::destroy() %p", this);
        AUDIO_DIAG(CATEGORY_OPENSLES, _id, "UrlAudioPlayer", "destroy",
                   AUDIO_KV("this", static_cast<const void*>(this))
                   .add("url", _url.c_str())
                   .add("playObj", static_cast<const void*>(_playObj)));
        SL_DESTROY_OBJ(_playObj);
        ALOGV("UrlAudioPlayer::destroy end");
        AUDIO_DIAG(CATEGORY_OPENSLES, _id, "UrlAudioPlayer", "destroy_done",
                   AUDIO_KV("this", static_cast<const void*>(this)));
    }
}

} // namespace cocos2d {
