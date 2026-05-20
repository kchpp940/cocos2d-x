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

#include "base/CCScenePreloadHelper.h"

#include "base/CCDirector.h"
#include "2d/CCScene.h"

NS_CC_BEGIN

ScenePreloadHelper* ScenePreloadHelper::s_instance = nullptr;

ScenePreloadHelper::ScenePreloadHelper()
: _autoReleaseOnExit(true)
{
}

ScenePreloadHelper::~ScenePreloadHelper()
{
    cancelAllPreloads();
    _configs.clear();
    _progressCallbacks.clear();
    _completionCallbacks.clear();
    _sceneNameMap.clear();
}

ScenePreloadHelper* ScenePreloadHelper::getInstance()
{
    if (!s_instance)
    {
        s_instance = new (std::nothrow) ScenePreloadHelper();
        if (s_instance)
        {
            s_instance->init();
        }
    }
    return s_instance;
}

void ScenePreloadHelper::destroyInstance()
{
    CC_SAFE_DELETE(s_instance);
}

bool ScenePreloadHelper::init()
{
    return true;
}

void ScenePreloadHelper::setPreloadConfig(const std::string& sceneName, const ScenePreloadConfig& config)
{
    std::lock_guard<std::mutex> lock(_mutex);
    _configs[sceneName] = config;
}

ScenePreloadConfig ScenePreloadHelper::getPreloadConfig(const std::string& sceneName) const
{
    std::lock_guard<std::mutex> lock(_mutex);
    auto it = _configs.find(sceneName);
    if (it != _configs.end())
    {
        return it->second;
    }
    return ScenePreloadConfig();
}

void ScenePreloadHelper::setPreloadConfigToScene(Scene* scene, const ScenePreloadConfig& config)
{
    if (scene)
    {
        scene->setPreloadConfig(config);
    }
}

void ScenePreloadHelper::preloadScene(const std::string& sceneName,
                                       ProgressCallback progressCallback,
                                       CompletionCallback completionCallback)
{
    std::lock_guard<std::mutex> lock(_mutex);
    auto configIt = _configs.find(sceneName);
    if (configIt == _configs.end())
    {
        CCLOG("ScenePreloadHelper: No preload config found for scene: %s", sceneName.c_str());
        if (completionCallback)
        {
            completionCallback(sceneName, false);
        }
        return;
    }

    preloadSceneWithConfig(sceneName, configIt->second, progressCallback, completionCallback);
}

void ScenePreloadHelper::preloadSceneWithConfig(const std::string& sceneName,
                                                 const ScenePreloadConfig& config,
                                                 ProgressCallback progressCallback,
                                                 CompletionCallback completionCallback)
{
    auto taskGroupIt = _taskGroups.find(sceneName);
    if (taskGroupIt != _taskGroups.end() && taskGroupIt->second && taskGroupIt->second->isRunning())
    {
        CCLOG("ScenePreloadHelper: Scene %s is already being preloaded", sceneName.c_str());
        return;
    }

    if (taskGroupIt != _taskGroups.end() && taskGroupIt->second)
    {
        taskGroupIt->second->cleanup();
        CC_SAFE_RELEASE(taskGroupIt->second);
        _taskGroups.erase(taskGroupIt);
    }

    PreloadTaskGroup* taskGroup = createTaskGroup(sceneName, config);
    if (!taskGroup)
    {
        CCLOG("ScenePreloadHelper: Failed to create task group for scene: %s", sceneName.c_str());
        if (completionCallback)
        {
            completionCallback(sceneName, false);
        }
        return;
    }

    _taskGroups[sceneName] = taskGroup;
    _progressCallbacks[sceneName] = progressCallback;
    _completionCallbacks[sceneName] = completionCallback;

    taskGroup->setProgressCallback([this, sceneName](int completed, int total, PreloadTask* task) {
        auto it = this->_progressCallbacks.find(sceneName);
        if (it != this->_progressCallbacks.end() && it->second)
        {
            it->second(sceneName, completed, total);
        }
    });

    taskGroup->setCompletionCallback([this, sceneName](bool allCompleted, int completed, int total) {
        auto it = this->_completionCallbacks.find(sceneName);
        if (it != this->_completionCallbacks.end() && it->second)
        {
            it->second(sceneName, allCompleted);
        }
    });

    taskGroup->start();
}

void ScenePreloadHelper::preloadSceneObject(Scene* scene,
                                            ProgressCallback progressCallback,
                                            CompletionCallback completionCallback)
{
    if (!scene)
    {
        if (completionCallback)
        {
            completionCallback("", false);
        }
        return;
    }

    std::string sceneName = scene->getDescription();
    _sceneNameMap[scene] = sceneName;

    if (progressCallback)
    {
        _progressCallbacks[sceneName] = progressCallback;
    }
    if (completionCallback)
    {
        _completionCallbacks[sceneName] = completionCallback;
    }

    auto* taskGroup = scene->getPreloadTaskGroup();
    if (taskGroup)
    {
        taskGroup->setProgressCallback([this, sceneName](int completed, int total, PreloadTask* task) {
            auto it = this->_progressCallbacks.find(sceneName);
            if (it != this->_progressCallbacks.end() && it->second)
            {
                it->second(sceneName, completed, total);
            }
        });

        taskGroup->setCompletionCallback([this, sceneName](bool allCompleted, int completed, int total) {
            auto it = this->_completionCallbacks.find(sceneName);
            if (it != this->_completionCallbacks.end() && it->second)
            {
                it->second(sceneName, allCompleted);
            }
        });
    }

    Director::getInstance()->preloadScene(scene);
}

void ScenePreloadHelper::cancelScenePreload(const std::string& sceneName)
{
    std::lock_guard<std::mutex> lock(_mutex);
    auto it = _taskGroups.find(sceneName);
    if (it != _taskGroups.end() && it->second)
    {
        it->second->cancel();
        it->second->releaseGroupResources();
        it->second->cleanup();
        CC_SAFE_RELEASE(it->second);
        _taskGroups.erase(it);
    }
    _progressCallbacks.erase(sceneName);
    _completionCallbacks.erase(sceneName);
}

void ScenePreloadHelper::cancelSceneObjectPreload(Scene* scene)
{
    if (scene)
    {
        scene->cancelPreload();
        auto* taskGroup = scene->getPreloadTaskGroup();
        if (taskGroup)
        {
            taskGroup->releaseGroupResources();
        }
    }
}

void ScenePreloadHelper::cancelAllPreloads()
{
    std::lock_guard<std::mutex> lock(_mutex);
    for (auto& pair : _taskGroups)
    {
        if (pair.second)
        {
            pair.second->cancel();
            pair.second->releaseGroupResources();
            pair.second->cleanup();
            CC_SAFE_RELEASE(pair.second);
        }
    }
    _taskGroups.clear();
    _progressCallbacks.clear();
    _completionCallbacks.clear();
}

bool ScenePreloadHelper::isPreloading(const std::string& sceneName) const
{
    std::lock_guard<std::mutex> lock(_mutex);
    auto it = _taskGroups.find(sceneName);
    if (it != _taskGroups.end() && it->second)
    {
        return it->second->isRunning();
    }
    return false;
}

bool ScenePreloadHelper::isSceneObjectPreloading(Scene* scene) const
{
    if (scene)
    {
        return scene->isPreloading();
    }
    return false;
}

float ScenePreloadHelper::getPreloadProgress(const std::string& sceneName) const
{
    std::lock_guard<std::mutex> lock(_mutex);
    auto it = _taskGroups.find(sceneName);
    if (it != _taskGroups.end() && it->second)
    {
        return it->second->getProgress();
    }
    return 0.0f;
}

float ScenePreloadHelper::getSceneObjectPreloadProgress(Scene* scene) const
{
    if (scene)
    {
        return scene->getPreloadProgress();
    }
    return 0.0f;
}

PreloadTaskGroup* ScenePreloadHelper::getTaskGroup(const std::string& sceneName) const
{
    std::lock_guard<std::mutex> lock(_mutex);
    auto it = _taskGroups.find(sceneName);
    if (it != _taskGroups.end())
    {
        return it->second;
    }
    return nullptr;
}

PreloadTaskGroup* ScenePreloadHelper::getSceneObjectTaskGroup(Scene* scene) const
{
    if (scene)
    {
        return scene->getPreloadTaskGroup();
    }
    return nullptr;
}

PreloadTaskGroup* ScenePreloadHelper::createTaskGroup(const std::string& sceneName, const ScenePreloadConfig& config)
{
    PreloadTaskGroup* taskGroup = PreloadTaskGroup::create(sceneName);
    if (!taskGroup)
    {
        return nullptr;
    }

    CC_SAFE_RETAIN(taskGroup);

    for (const auto& texturePath : config.texturePaths)
    {
        taskGroup->addTextureTask(texturePath);
    }

    for (const auto& plistPath : config.spriteFramePlistPaths)
    {
        taskGroup->addSpriteFrameTask(plistPath);
    }

    for (const auto& pair : config.spriteFramePlistWithTexturePaths)
    {
        taskGroup->addSpriteFrameTask(pair.first, pair.second);
    }

    for (const auto& plistPath : config.animationPlistPaths)
    {
        taskGroup->addAnimationTask(plistPath);
    }

    for (const auto& audioPath : config.audioPaths)
    {
        taskGroup->addAudioTask(audioPath);
    }

    return taskGroup;
}

void ScenePreloadHelper::removeTaskGroup(const std::string& sceneName)
{
    auto it = _taskGroups.find(sceneName);
    if (it != _taskGroups.end() && it->second)
    {
        it->second->cleanup();
        CC_SAFE_RELEASE(it->second);
        _taskGroups.erase(it);
    }
}

NS_CC_END
