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

#ifndef __CCPRELOAD_TASK_H__
#define __CCPRELOAD_TASK_H__

#include <atomic>
#include <functional>
#include <memory>
#include <mutex>
#include <string>
#include <unordered_set>
#include <unordered_map>
#include <vector>

#include "base/CCRef.h"

NS_CC_BEGIN

class Texture2D;
class SpriteFrame;
class Animation;
class PreloadTaskGroup;

enum class PreloadType
{
    TEXTURE,
    SPRITE_FRAME,
    ANIMATION,
    AUDIO
};

enum class PreloadTaskState
{
    PENDING,
    LOADING,
    COMPLETED,
    CANCELLED,
    FAILED
};

struct PreloadRegisteredFrame
{
    std::string frameName;
    bool registered;

    PreloadRegisteredFrame()
    : registered(false)
    {
    }

    PreloadRegisteredFrame(const std::string& name)
    : frameName(name)
    , registered(false)
    {
    }
};

struct PreloadRegisteredAnimation
{
    std::string animationName;
    bool registered;

    PreloadRegisteredAnimation()
    : registered(false)
    {
    }

    PreloadRegisteredAnimation(const std::string& name)
    : animationName(name)
    , registered(false)
    {
    }
};

struct PreloadResourceInfo
{
    PreloadType type;
    std::string filePath;
    std::string texturePath;
    Texture2D* texture;
    std::vector<std::unique_ptr<PreloadRegisteredFrame>> registeredFrames;
    std::vector<std::unique_ptr<PreloadRegisteredAnimation>> registeredAnimations;
    bool textureLoaded;
    bool audioLoaded;

    PreloadResourceInfo()
    : type(PreloadType::TEXTURE)
    , texture(nullptr)
    , textureLoaded(false)
    , audioLoaded(false)
    {
    }
};

class CC_DLL PreloadToken
{
public:
    PreloadToken();
    ~PreloadToken();

    PreloadToken(const PreloadToken&) = delete;
    PreloadToken& operator=(const PreloadToken&) = delete;

    bool isCancelled() const { return _cancelled.load(); }
    void cancel() { _cancelled.store(true); }

    void setGroup(PreloadTaskGroup* group) { _group = group; }
    PreloadTaskGroup* getGroup() const { return _group; }

    void bind(const std::function<void()>& unbindFunc);
    void unbind();

    void addResourceInfo(PreloadResourceInfo* info) { _resourceInfos.push_back(info); }
    const std::vector<PreloadResourceInfo*>& getResourceInfos() const { return _resourceInfos; }

private:
    std::atomic<bool> _cancelled;
    PreloadTaskGroup* _group;
    std::function<void()> _unbindFunc;
    std::vector<PreloadResourceInfo*> _resourceInfos;
    std::mutex _mutex;
};

class CC_DLL PreloadTask : public Ref
{
public:
    using Callback = std::function<void(PreloadTask* task)>;

    static PreloadTask* create(PreloadType type, const std::string& filePath);

    PreloadType getType() const { return _type; }
    const std::string& getFilePath() const { return _filePath; }
    const std::string& getTextureFilePath() const { return _textureFilePath; }
    void setTextureFilePath(const std::string& path) { _textureFilePath = path; }

    PreloadTaskState getState() const { return _state.load(); }
    bool isCompleted() const { return _state.load() == PreloadTaskState::COMPLETED; }
    bool isCancelled() const { return _state.load() == PreloadTaskState::CANCELLED; }
    bool isFailed() const { return _state.load() == PreloadTaskState::FAILED; }
    bool isLoading() const { return _state.load() == PreloadTaskState::LOADING; }

    std::shared_ptr<PreloadToken> getToken() const { return _token; }

    PreloadResourceInfo& getResourceInfo() { return _resourceInfo; }
    const PreloadResourceInfo& getResourceInfo() const { return _resourceInfo; }

    void cancel();
    void execute();
    void complete();
    void fail();

    void setOnCompleteCallback(Callback callback) { _onCompleteCallback = callback; }
    void setOnCancelCallback(Callback callback) { _onCancelCallback = callback; }
    void setOnFailCallback(Callback callback) { _onFailCallback = callback; }

    Texture2D* getTexture() const { return _texture; }
    void setTexture(Texture2D* texture) { _texture = texture; }

    bool isAutoRelease() const { return _autoRelease; }
    void setAutoRelease(bool autoRelease) { _autoRelease = autoRelease; }

    PreloadRegisteredFrame* addRegisteredFrame(const std::string& name);
    PreloadRegisteredAnimation* addRegisteredAnimation(const std::string& name);

    void rollback();

    void cleanup();

protected:
    PreloadTask();
    virtual ~PreloadTask();

    bool init(PreloadType type, const std::string& filePath);

private:
    PreloadType _type;
    std::string _filePath;
    std::string _textureFilePath;
    std::atomic<PreloadTaskState> _state;
    Texture2D* _texture;
    bool _autoRelease;
    std::shared_ptr<PreloadToken> _token;
    PreloadResourceInfo _resourceInfo;

    Callback _onCompleteCallback;
    Callback _onCancelCallback;
    Callback _onFailCallback;

    std::mutex _mutex;
};

struct SubTaskContext
{
    PreloadTask* parentTask;
    PreloadTask* subTask;
    int pendingCount;
    bool hasFailure;

    SubTaskContext()
    : parentTask(nullptr)
    , subTask(nullptr)
    , pendingCount(0)
    , hasFailure(false)
    {
    }
};

class CC_DLL PreloadTaskGroup : public Ref
{
public:
    using ProgressCallback = std::function<void(int completed, int total, PreloadTask* task)>;
    using CompletionCallback = std::function<void(bool allCompleted, int completed, int total)>;

    static PreloadTaskGroup* create();
    static PreloadTaskGroup* create(const std::string& name);

    const std::string& getName() const { return _name; }
    void setName(const std::string& name) { _name = name; }

    PreloadTask* addTextureTask(const std::string& filePath);
    PreloadTask* addSpriteFrameTask(const std::string& plistPath);
    PreloadTask* addSpriteFrameTask(const std::string& plistPath, const std::string& texturePath);
    PreloadTask* addAnimationTask(const std::string& plistPath);
    PreloadTask* addAudioTask(const std::string& filePath);

    void addTask(PreloadTask* task);

    void start();
    void cancel();
    void releaseGroupResources();

    bool isRunning() const { return _running.load(); }
    bool isCancelled() const { return _cancelled.load(); }
    bool isCompleted() const { return _completedCount.load() >= _totalCount.load(); }

    int getTotalCount() const { return _totalCount.load(); }
    int getCompletedCount() const { return _completedCount.load(); }
    int getCancelledCount() const { return _cancelledCount.load(); }
    int getFailedCount() const { return _failedCount.load(); }
    float getProgress() const;

    void setProgressCallback(ProgressCallback callback) { _progressCallback = callback; }
    void setCompletionCallback(CompletionCallback callback) { _completionCallback = callback; }

    std::vector<PreloadTask*> getCompletedTasks() const;
    std::vector<PreloadTask*> getFailedTasks() const;

    void onTaskComplete(PreloadTask* task);
    void onTaskFail(PreloadTask* task);
    void onTaskCancel(PreloadTask* task);

    void cleanup();

protected:
    PreloadTaskGroup();
    virtual ~PreloadTaskGroup();

    bool init();
    bool initWithName(const std::string& name);

    void loadTexture(PreloadTask* task);
    void loadSpriteFrame(PreloadTask* task);
    void loadAnimation(PreloadTask* task);
    void loadAudio(PreloadTask* task);

    void registerSpriteFrames(PreloadTask* task, const std::string& plistPath, Texture2D* texture);
    void registerAnimations(PreloadTask* task, const std::string& plistPath, const std::shared_ptr<PreloadToken>& token);

    void checkCompletion();

    void rollbackTask(PreloadTask* task);

    void releaseTextureResource(PreloadResourceInfo& info);
    void releaseSpriteFrameResource(PreloadResourceInfo& info);
    void releaseAnimationResource(PreloadResourceInfo& info);
    void releaseAudioResource(PreloadResourceInfo& info);

private:
    std::string _name;
    std::vector<PreloadTask*> _tasks;

    std::atomic<bool> _running;
    std::atomic<bool> _cancelled;
    std::atomic<int> _totalCount;
    std::atomic<int> _completedCount;
    std::atomic<int> _cancelledCount;
    std::atomic<int> _failedCount;

    ProgressCallback _progressCallback;
    CompletionCallback _completionCallback;

    mutable std::mutex _mutex;
    std::mutex _callbackMutex;
};

NS_CC_END

#endif
