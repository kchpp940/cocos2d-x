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

#include "base/CCPreloadTask.h"

#include "base/CCDirector.h"
#include "base/CCScheduler.h"
#include "2d/CCSpriteFrameCache.h"
#include "2d/CCAnimationCache.h"
#include "audio/include/AudioEngine.h"
#include "renderer/CCTextureCache.h"
#include "renderer/CCTexture2D.h"
#include "platform/CCFileUtils.h"

NS_CC_BEGIN

PreloadToken::PreloadToken()
: _cancelled(false)
, _group(nullptr)
{
}

PreloadToken::~PreloadToken()
{
    unbind();
}

void PreloadToken::bind(const std::function<void()>& unbindFunc)
{
    std::lock_guard<std::mutex> lock(_mutex);
    _unbindFunc = unbindFunc;
}

void PreloadToken::unbind()
{
    std::lock_guard<std::mutex> lock(_mutex);
    if (_unbindFunc)
    {
        _unbindFunc();
        _unbindFunc = nullptr;
    }
}

PreloadTask::PreloadTask()
: _type(PreloadType::TEXTURE)
, _state(PreloadTaskState::PENDING)
, _texture(nullptr)
, _autoRelease(true)
, _token(std::make_shared<PreloadToken>())
{
}

PreloadTask::~PreloadTask()
{
}

PreloadTask* PreloadTask::create(PreloadType type, const std::string& filePath)
{
    auto* task = new (std::nothrow) PreloadTask();
    if (task && task->init(type, filePath))
    {
        task->autorelease();
        return task;
    }
    CC_SAFE_DELETE(task);
    return nullptr;
}

bool PreloadTask::init(PreloadType type, const std::string& filePath)
{
    _type = type;
    _filePath = filePath;
    _state = PreloadTaskState::PENDING;
    _texture = nullptr;
    _autoRelease = true;
    _token = std::make_shared<PreloadToken>();

    _resourceInfo.type = type;
    _resourceInfo.filePath = filePath;
    _resourceInfo.texture = nullptr;
    _resourceInfo.textureLoaded = false;
    _resourceInfo.audioLoaded = false;

    _token->addResourceInfo(&_resourceInfo);

    return true;
}

PreloadRegisteredFrame* PreloadTask::addRegisteredFrame(const std::string& name)
{
    auto frame = std::make_unique<PreloadRegisteredFrame>(name);
    auto* ptr = frame.get();
    _resourceInfo.registeredFrames.push_back(std::move(frame));
    return ptr;
}

PreloadRegisteredAnimation* PreloadTask::addRegisteredAnimation(const std::string& name)
{
    auto anim = std::make_unique<PreloadRegisteredAnimation>(name);
    auto* ptr = anim.get();
    _resourceInfo.registeredAnimations.push_back(std::move(anim));
    return ptr;
}

void PreloadTask::cancel()
{
    std::lock_guard<std::mutex> lock(_mutex);
    auto state = _state.load();
    if (state == PreloadTaskState::LOADING || state == PreloadTaskState::PENDING)
    {
        _state = PreloadTaskState::CANCELLED;
        _token->cancel();
        rollback();
        if (_onCancelCallback)
        {
            _onCancelCallback(this);
        }
    }
}

void PreloadTask::rollback()
{
    auto* spriteFrameCache = SpriteFrameCache::getInstance();
    auto* animationCache = AnimationCache::getInstance();
    auto* textureCache = Director::getInstance()->getTextureCache();

    if (spriteFrameCache)
    {
        for (auto& frameInfo : _resourceInfo.registeredFrames)
        {
            if (frameInfo->registered)
            {
                spriteFrameCache->removeSpriteFrameByName(frameInfo->frameName);
                frameInfo->registered = false;
            }
        }
    }

    if (animationCache)
    {
        for (auto& animInfo : _resourceInfo.registeredAnimations)
        {
            if (animInfo->registered)
            {
                animationCache->removeAnimation(animInfo->animationName);
                animInfo->registered = false;
            }
        }
    }

    if (_resourceInfo.texture && textureCache)
    {
        if (_resourceInfo.textureLoaded && _texture->getReferenceCount() <= 1)
        {
            textureCache->removeTexture(_texture);
        }
        _resourceInfo.texture = nullptr;
        _resourceInfo.textureLoaded = false;
    }
}

void PreloadTask::execute()
{
    std::lock_guard<std::mutex> lock(_mutex);
    if (_state.load() == PreloadTaskState::PENDING)
    {
        _state = PreloadTaskState::LOADING;
    }
}

void PreloadTask::complete()
{
    std::lock_guard<std::mutex> lock(_mutex);
    if (_state.load() == PreloadTaskState::LOADING)
    {
        _state = PreloadTaskState::COMPLETED;
        if (_onCompleteCallback)
        {
            _onCompleteCallback(this);
        }
    }
}

void PreloadTask::fail()
{
    std::lock_guard<std::mutex> lock(_mutex);
    if (_state.load() == PreloadTaskState::LOADING)
    {
        _state = PreloadTaskState::FAILED;
        rollback();
        if (_onFailCallback)
        {
            _onFailCallback(this);
        }
    }
}

void PreloadTask::cleanup()
{
    _token->unbind();
    _onCompleteCallback = nullptr;
    _onCancelCallback = nullptr;
    _onFailCallback = nullptr;
}

PreloadTaskGroup::PreloadTaskGroup()
: _running(false)
, _cancelled(false)
, _totalCount(0)
, _completedCount(0)
, _cancelledCount(0)
, _failedCount(0)
{
}

PreloadTaskGroup::~PreloadTaskGroup()
{
    cleanup();
}

PreloadTaskGroup* PreloadTaskGroup::create()
{
    auto* group = new (std::nothrow) PreloadTaskGroup();
    if (group && group->init())
    {
        group->autorelease();
        return group;
    }
    CC_SAFE_DELETE(group);
    return nullptr;
}

PreloadTaskGroup* PreloadTaskGroup::create(const std::string& name)
{
    auto* group = new (std::nothrow) PreloadTaskGroup();
    if (group && group->initWithName(name))
    {
        group->autorelease();
        return group;
    }
    CC_SAFE_DELETE(group);
    return nullptr;
}

bool PreloadTaskGroup::init()
{
    return true;
}

bool PreloadTaskGroup::initWithName(const std::string& name)
{
    _name = name;
    return true;
}

PreloadTask* PreloadTaskGroup::addTextureTask(const std::string& filePath)
{
    if (_running.load())
    {
        CCLOG("PreloadTaskGroup: Cannot add tasks after starting");
        return nullptr;
    }

    auto* task = PreloadTask::create(PreloadType::TEXTURE, filePath);
    addTask(task);
    return task;
}

PreloadTask* PreloadTaskGroup::addSpriteFrameTask(const std::string& plistPath)
{
    if (_running.load())
    {
        CCLOG("PreloadTaskGroup: Cannot add tasks after starting");
        return nullptr;
    }

    auto* task = PreloadTask::create(PreloadType::SPRITE_FRAME, plistPath);
    addTask(task);
    return task;
}

PreloadTask* PreloadTaskGroup::addSpriteFrameTask(const std::string& plistPath, const std::string& texturePath)
{
    if (_running.load())
    {
        CCLOG("PreloadTaskGroup: Cannot add tasks after starting");
        return nullptr;
    }

    auto* task = PreloadTask::create(PreloadType::SPRITE_FRAME, plistPath);
    task->setTextureFilePath(texturePath);
    task->getResourceInfo().texturePath = texturePath;
    addTask(task);
    return task;
}

PreloadTask* PreloadTaskGroup::addAnimationTask(const std::string& plistPath)
{
    if (_running.load())
    {
        CCLOG("PreloadTaskGroup: Cannot add tasks after starting");
        return nullptr;
    }

    auto* task = PreloadTask::create(PreloadType::ANIMATION, plistPath);
    addTask(task);
    return task;
}

PreloadTask* PreloadTaskGroup::addAudioTask(const std::string& filePath)
{
    if (_running.load())
    {
        CCLOG("PreloadTaskGroup: Cannot add tasks after starting");
        return nullptr;
    }

    auto* task = PreloadTask::create(PreloadType::AUDIO, filePath);
    addTask(task);
    return task;
}

void PreloadTaskGroup::addTask(PreloadTask* task)
{
    if (!task || _running.load())
    {
        return;
    }

    std::lock_guard<std::mutex> lock(_mutex);
    _tasks.push_back(task);
    CC_SAFE_RETAIN(task);
    _totalCount++;

    task->getToken()->setGroup(this);
}

void PreloadTaskGroup::start()
{
    if (_running.load())
    {
        CCLOG("PreloadTaskGroup: Already running");
        return;
    }

    if (_tasks.empty())
    {
        CCLOG("PreloadTaskGroup: No tasks to load");
        return;
    }

    _running = true;
    _cancelled = false;
    _completedCount = 0;
    _cancelledCount = 0;
    _failedCount = 0;

    for (auto* task : _tasks)
    {
        if (_cancelled.load())
        {
            break;
        }

        task->execute();

        switch (task->getType())
        {
            case PreloadType::TEXTURE:
                loadTexture(task);
                break;
            case PreloadType::SPRITE_FRAME:
                loadSpriteFrame(task);
                break;
            case PreloadType::ANIMATION:
                loadAnimation(task);
                break;
            case PreloadType::AUDIO:
                loadAudio(task);
                break;
        }
    }
}

void PreloadTaskGroup::cancel()
{
    if (!_running.load() || _cancelled.load())
    {
        return;
    }

    _cancelled = true;

    for (auto* task : _tasks)
    {
        auto state = task->getState();
        if (state == PreloadTaskState::LOADING || state == PreloadTaskState::PENDING)
        {
            task->cancel();
        }
        else if (state == PreloadTaskState::COMPLETED)
        {
            rollbackTask(task);
        }
    }

    checkCompletion();
}

void PreloadTaskGroup::rollbackTask(PreloadTask* task)
{
    task->rollback();
}

void PreloadTaskGroup::releaseGroupResources()
{
    for (auto* task : _tasks)
    {
        auto state = task->getState();
        if (state != PreloadTaskState::COMPLETED)
        {
            continue;
        }

        auto& info = task->getResourceInfo();

        switch (info.type)
        {
            case PreloadType::TEXTURE:
                releaseTextureResource(info);
                break;
            case PreloadType::SPRITE_FRAME:
                releaseSpriteFrameResource(info);
                break;
            case PreloadType::ANIMATION:
                releaseAnimationResource(info);
                break;
            case PreloadType::AUDIO:
                releaseAudioResource(info);
                break;
        }
    }
}

void PreloadTaskGroup::releaseTextureResource(PreloadResourceInfo& info)
{
    if (!info.texture || !info.textureLoaded)
    {
        return;
    }

    if (info.texture->getReferenceCount() > 1)
    {
        CCLOG("PreloadTaskGroup: Texture %s has external references, skipping release", info.filePath.c_str());
        return;
    }

    auto* textureCache = Director::getInstance()->getTextureCache();
    if (textureCache)
    {
        textureCache->removeTexture(info.texture);
    }
    info.texture = nullptr;
    info.textureLoaded = false;
}

void PreloadTaskGroup::releaseSpriteFrameResource(PreloadResourceInfo& info)
{
    auto* spriteFrameCache = SpriteFrameCache::getInstance();
    if (!spriteFrameCache)
    {
        return;
    }

    bool hasExternalRef = false;
    for (auto& frameInfo : info.registeredFrames)
    {
        if (frameInfo->registered)
        {
            auto* frame = spriteFrameCache->getSpriteFrameByName(frameInfo->frameName);
            if (frame && frame->getReferenceCount() > 1)
            {
                hasExternalRef = true;
                break;
            }
        }
    }

    if (hasExternalRef)
    {
        CCLOG("PreloadTaskGroup: SpriteFrames from %s have external references, skipping release", info.filePath.c_str());
        return;
    }

    for (auto& frameInfo : info.registeredFrames)
    {
        if (frameInfo->registered)
        {
            spriteFrameCache->removeSpriteFrameByName(frameInfo->frameName);
            frameInfo->registered = false;
        }
    }

    if (info.texture && info.textureLoaded && info.texture->getReferenceCount() <= 1)
    {
        auto* textureCache = Director::getInstance()->getTextureCache();
        if (textureCache)
        {
            textureCache->removeTexture(info.texture);
        }
    }

    info.texture = nullptr;
    info.textureLoaded = false;
}

void PreloadTaskGroup::releaseAnimationResource(PreloadResourceInfo& info)
{
    auto* animationCache = AnimationCache::getInstance();
    if (!animationCache)
    {
        return;
    }

    bool hasExternalRef = false;
    for (auto& animInfo : info.registeredAnimations)
    {
        if (animInfo->registered)
        {
            auto* anim = animationCache->getAnimation(animInfo->animationName);
            if (anim && anim->getReferenceCount() > 1)
            {
                hasExternalRef = true;
                break;
            }
        }
    }

    if (hasExternalRef)
    {
        CCLOG("PreloadTaskGroup: Animations from %s have external references, skipping release", info.filePath.c_str());
        return;
    }

    for (auto& animInfo : info.registeredAnimations)
    {
        if (animInfo->registered)
        {
            animationCache->removeAnimation(animInfo->animationName);
            animInfo->registered = false;
        }
    }
}

void PreloadTaskGroup::releaseAudioResource(PreloadResourceInfo& info)
{
    if (info.audioLoaded)
    {
        AudioEngine::uncache(info.filePath);
        info.audioLoaded = false;
    }
}

float PreloadTaskGroup::getProgress() const
{
    auto total = _totalCount.load();
    if (total == 0)
    {
        return 1.0f;
    }
    return static_cast<float>(_completedCount.load()) / static_cast<float>(total);
}

std::vector<PreloadTask*> PreloadTaskGroup::getCompletedTasks() const
{
    std::lock_guard<std::mutex> lock(_mutex);
    std::vector<PreloadTask*> result;
    for (auto* task : _tasks)
    {
        if (task->isCompleted())
        {
            result.push_back(task);
        }
    }
    return result;
}

std::vector<PreloadTask*> PreloadTaskGroup::getFailedTasks() const
{
    std::lock_guard<std::mutex> lock(_mutex);
    std::vector<PreloadTask*> result;
    for (auto* task : _tasks)
    {
        if (task->isFailed())
        {
            result.push_back(task);
        }
    }
    return result;
}

void PreloadTaskGroup::cleanup()
{
    for (auto* task : _tasks)
    {
        task->cleanup();
        CC_SAFE_RELEASE(task);
    }
    _tasks.clear();
    _progressCallback = nullptr;
    _completionCallback = nullptr;
}

void PreloadTaskGroup::loadTexture(PreloadTask* task)
{
    auto* textureCache = Director::getInstance()->getTextureCache();
    if (!textureCache)
    {
        onTaskFail(task);
        return;
    }

    std::string filePath = task->getFilePath();
    auto token = task->getToken();

    textureCache->addImageAsync(filePath, [this, task, token](Texture2D* texture) {
        if (token->isCancelled() || this->_cancelled.load())
        {
            if (texture)
            {
                auto* textureCache = Director::getInstance()->getTextureCache();
                if (textureCache)
                {
                    textureCache->removeTexture(texture);
                }
            }
            this->onTaskCancel(task);
            return;
        }

        if (texture)
        {
            task->setTexture(texture);
            task->getResourceInfo().texture = texture;
            task->getResourceInfo().textureLoaded = true;
            task->complete();
            this->onTaskComplete(task);
        }
        else
        {
            task->fail();
            this->onTaskFail(task);
        }
    }, token);
}

void PreloadTaskGroup::loadSpriteFrame(PreloadTask* task)
{
    std::string plistPath = task->getFilePath();
    std::string texturePath = task->getTextureFilePath();
    auto token = task->getToken();

    auto* spriteFrameCache = SpriteFrameCache::getInstance();
    auto* textureCache = Director::getInstance()->getTextureCache();

    if (!spriteFrameCache || !textureCache)
    {
        onTaskFail(task);
        return;
    }

    std::string fullPath = FileUtils::getInstance()->fullPathForFilename(plistPath);
    ValueMap dict = FileUtils::getInstance()->getValueMapFromFile(fullPath);

    if (token->isCancelled() || _cancelled.load())
    {
        onTaskCancel(task);
        return;
    }

    if (dict.find("frames") != dict.end())
    {
        ValueMap& framesDict = dict["frames"].asValueMap();
        for (const auto& pair : framesDict)
        {
            task->addRegisteredFrame(pair.first);
        }
    }

    if (texturePath.empty())
    {
        if (dict.find("metadata") != dict.end())
        {
            ValueMap& metadataDict = dict["metadata"].asValueMap();
            texturePath = metadataDict["textureFileName"].asString();
            if (!texturePath.empty())
            {
                texturePath = FileUtils::getInstance()->fullPathFromRelativeFile(texturePath, plistPath);
            }
        }

        if (texturePath.empty())
        {
            texturePath = plistPath;
            size_t startPos = texturePath.find_last_of('.');
            if (startPos != std::string::npos)
            {
                texturePath = texturePath.erase(startPos);
            }
            texturePath = texturePath.append(".png");
        }
    }

    task->getResourceInfo().texturePath = texturePath;

    if (token->isCancelled() || _cancelled.load())
    {
        onTaskCancel(task);
        return;
    }

    textureCache->addImageAsync(texturePath, [this, task, plistPath, token](Texture2D* texture) {
        if (token->isCancelled() || this->_cancelled.load())
        {
            if (texture)
            {
                auto* textureCache = Director::getInstance()->getTextureCache();
                if (textureCache)
                {
                    textureCache->removeTexture(texture);
                }
            }
            this->onTaskCancel(task);
            return;
        }

        if (texture)
        {
            task->setTexture(texture);
            task->getResourceInfo().texture = texture;
            task->getResourceInfo().textureLoaded = true;

            this->registerSpriteFrames(task, plistPath, texture);
        }
        else
        {
            task->fail();
            this->onTaskFail(task);
        }
    }, token);
}

void PreloadTaskGroup::registerSpriteFrames(PreloadTask* task, const std::string& plistPath, Texture2D* texture)
{
    auto token = task->getToken();

    if (token->isCancelled() || _cancelled.load())
    {
        task->rollback();
        onTaskCancel(task);
        return;
    }

    auto* spriteFrameCache = SpriteFrameCache::getInstance();

    spriteFrameCache->addSpriteFramesWithFile(plistPath, texture);

    for (auto& frameInfo : task->getResourceInfo().registeredFrames)
    {
        frameInfo->registered = true;
    }

    task->complete();
    onTaskComplete(task);
}

void PreloadTaskGroup::loadAnimation(PreloadTask* task)
{
    std::string plistPath = task->getFilePath();
    auto token = task->getToken();

    auto* animationCache = AnimationCache::getInstance();

    if (!animationCache)
    {
        onTaskFail(task);
        return;
    }

    std::string fullPath = FileUtils::getInstance()->fullPathForFilename(plistPath);
    ValueMap dict = FileUtils::getInstance()->getValueMapFromFile(fullPath);

    if (token->isCancelled() || _cancelled.load())
    {
        onTaskCancel(task);
        return;
    }

    if (dict.find("animations") != dict.end())
    {
        ValueMap& animationsDict = dict["animations"].asValueMap();
        for (const auto& pair : animationsDict)
        {
            task->addRegisteredAnimation(pair.first);
        }
    }

    std::vector<std::string> spriteSheetsToLoad;
    auto propsItr = dict.find("properties");
    if (propsItr != dict.end())
    {
        const ValueMap& properties = propsItr->second.asValueMap();
        auto spritesheetsItr = properties.find("spritesheets");
        if (spritesheetsItr != properties.end())
        {
            const ValueVector& spritesheets = spritesheetsItr->second.asValueVector();
            for (const auto& value : spritesheets)
            {
                std::string path = FileUtils::getInstance()->fullPathFromRelativeFile(value.asString(), plistPath);
                spriteSheetsToLoad.push_back(path);
            }
        }
    }

    if (!spriteSheetsToLoad.empty())
    {
        auto subContext = std::make_shared<SubTaskContext>();
        subContext->parentTask = task;
        subContext->pendingCount = static_cast<int>(spriteSheetsToLoad.size());
        subContext->hasFailure = false;

        task->retain();

        for (const auto& sheetPath : spriteSheetsToLoad)
        {
            if (token->isCancelled() || _cancelled.load())
            {
                task->release();
                onTaskCancel(task);
                return;
            }

            auto* sheetTask = PreloadTask::create(PreloadType::SPRITE_FRAME, sheetPath);
            sheetTask->retain();

            sheetTask->setOnCompleteCallback([this, task, token, sheetTask, subContext](PreloadTask* t) {
                if (token->isCancelled() || this->_cancelled.load())
                {
                    sheetTask->release();
                    subContext->pendingCount--;
                    if (subContext->pendingCount == 0)
                    {
                        this->onTaskCancel(task);
                        task->release();
                    }
                    return;
                }

                sheetTask->release();
                subContext->pendingCount--;

                if (subContext->pendingCount == 0)
                {
                    if (subContext->hasFailure)
                    {
                        task->fail();
                        this->onTaskFail(task);
                    }
                    else
                    {
                        this->registerAnimations(task, task->getFilePath(), token);
                    }
                    task->release();
                }
            });

            sheetTask->setOnFailCallback([this, task, token, sheetTask, subContext](PreloadTask* t) {
                sheetTask->release();
                subContext->hasFailure = true;
                subContext->pendingCount--;

                if (subContext->pendingCount == 0)
                {
                    task->fail();
                    this->onTaskFail(task);
                    task->release();
                }
            });

            sheetTask->setOnCancelCallback([this, task, token, sheetTask, subContext](PreloadTask* t) {
                sheetTask->release();
                subContext->pendingCount--;

                if (subContext->pendingCount == 0)
                {
                    this->onTaskCancel(task);
                    task->release();
                }
            });

            sheetTask->execute();
            loadSpriteFrame(sheetTask);
        }
    }
    else
    {
        registerAnimations(task, plistPath, token);
    }
}

void PreloadTaskGroup::registerAnimations(PreloadTask* task, const std::string& plistPath, const std::shared_ptr<PreloadToken>& token)
{
    if (token->isCancelled() || _cancelled.load())
    {
        task->rollback();
        onTaskCancel(task);
        return;
    }

    Director::getInstance()->getScheduler()->performFunctionInCocosThread([this, task, plistPath, token]() {
        if (token->isCancelled() || this->_cancelled.load())
        {
            task->rollback();
            this->onTaskCancel(task);
            return;
        }

        auto* animationCache = AnimationCache::getInstance();
        animationCache->addAnimationsWithFile(plistPath);

        for (auto& animInfo : task->getResourceInfo().registeredAnimations)
        {
            animInfo->registered = true;
        }

        task->complete();
        this->onTaskComplete(task);
    });
}

void PreloadTaskGroup::loadAudio(PreloadTask* task)
{
    std::string filePath = task->getFilePath();
    auto token = task->getToken();

    AudioEngine::preload(filePath, [this, task, token](bool isSuccess) {
        if (token->isCancelled() || this->_cancelled.load())
        {
            if (isSuccess)
            {
                AudioEngine::uncache(task->getFilePath());
            }
            this->onTaskCancel(task);
            return;
        }

        if (isSuccess)
        {
            task->getResourceInfo().audioLoaded = true;
            task->complete();
            this->onTaskComplete(task);
        }
        else
        {
            task->fail();
            this->onTaskFail(task);
        }
    }, token);
}

void PreloadTaskGroup::onTaskComplete(PreloadTask* task)
{
    std::lock_guard<std::mutex> lock(_callbackMutex);
    _completedCount++;

    if (_progressCallback)
    {
        _progressCallback(_completedCount.load(), _totalCount.load(), task);
    }

    checkCompletion();
}

void PreloadTaskGroup::onTaskFail(PreloadTask* task)
{
    std::lock_guard<std::mutex> lock(_callbackMutex);
    _failedCount++;

    if (_progressCallback)
    {
        _progressCallback(_completedCount.load(), _totalCount.load(), task);
    }

    checkCompletion();
}

void PreloadTaskGroup::onTaskCancel(PreloadTask* task)
{
    std::lock_guard<std::mutex> lock(_callbackMutex);
    _cancelledCount++;

    checkCompletion();
}

void PreloadTaskGroup::checkCompletion()
{
    auto processedCount = _completedCount.load() + _cancelledCount.load() + _failedCount.load();
    if (processedCount >= _totalCount.load())
    {
        _running = false;

        if (_completionCallback)
        {
            bool allCompleted = (_completedCount.load() == _totalCount.load());
            _completionCallback(allCompleted, _completedCount.load(), _totalCount.load());
        }
    }
}

NS_CC_END
