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

#ifndef __CCSCENE_PRELOAD_HELPER_H__
#define __CCSCENE_PRELOAD_HELPER_H__

#include <functional>
#include <string>
#include <unordered_map>
#include <vector>

#include "base/CCRef.h"
#include "base/CCPreloadTask.h"

NS_CC_BEGIN

class Scene;

struct ScenePreloadConfig
{
    std::vector<std::string> texturePaths;
    std::vector<std::string> spriteFramePlistPaths;
    std::vector<std::pair<std::string, std::string>> spriteFramePlistWithTexturePaths;
    std::vector<std::string> animationPlistPaths;
    std::vector<std::string> audioPaths;

    void addTexture(const std::string& path) { texturePaths.push_back(path); }
    void addSpriteFrame(const std::string& plistPath) { spriteFramePlistPaths.push_back(plistPath); }
    void addSpriteFrame(const std::string& plistPath, const std::string& texturePath) {
        spriteFramePlistWithTexturePaths.push_back({plistPath, texturePath});
    }
    void addAnimation(const std::string& plistPath) { animationPlistPaths.push_back(plistPath); }
    void addAudio(const std::string& path) { audioPaths.push_back(path); }
};

class CC_DLL ScenePreloadHelper : public Ref
{
public:
    using ProgressCallback = std::function<void(const std::string& sceneName, int completed, int total)>;
    using CompletionCallback = std::function<void(const std::string& sceneName, bool success)>;

    static ScenePreloadHelper* getInstance();
    static void destroyInstance();

    void setPreloadConfig(const std::string& sceneName, const ScenePreloadConfig& config);
    ScenePreloadConfig getPreloadConfig(const std::string& sceneName) const;

    void setPreloadConfigToScene(Scene* scene, const ScenePreloadConfig& config);

    void preloadScene(const std::string& sceneName,
                      ProgressCallback progressCallback = nullptr,
                      CompletionCallback completionCallback = nullptr);

    void preloadSceneWithConfig(const std::string& sceneName,
                                const ScenePreloadConfig& config,
                                ProgressCallback progressCallback = nullptr,
                                CompletionCallback completionCallback = nullptr);

    void preloadSceneObject(Scene* scene,
                            ProgressCallback progressCallback = nullptr,
                            CompletionCallback completionCallback = nullptr);

    void cancelScenePreload(const std::string& sceneName);
    void cancelSceneObjectPreload(Scene* scene);
    void cancelAllPreloads();

    bool isPreloading(const std::string& sceneName) const;
    bool isSceneObjectPreloading(Scene* scene) const;
    float getPreloadProgress(const std::string& sceneName) const;
    float getSceneObjectPreloadProgress(Scene* scene) const;

    PreloadTaskGroup* getTaskGroup(const std::string& sceneName) const;
    PreloadTaskGroup* getSceneObjectTaskGroup(Scene* scene) const;

    void setAutoReleaseOnExit(bool autoRelease) { _autoReleaseOnExit = autoRelease; }
    bool isAutoReleaseOnExit() const { return _autoReleaseOnExit; }

protected:
    ScenePreloadHelper();
    virtual ~ScenePreloadHelper();

    bool init();

    PreloadTaskGroup* createTaskGroup(const std::string& sceneName, const ScenePreloadConfig& config);
    void removeTaskGroup(const std::string& sceneName);

private:
    static ScenePreloadHelper* s_instance;

    std::unordered_map<std::string, ScenePreloadConfig> _configs;
    std::unordered_map<std::string, PreloadTaskGroup*> _taskGroups;
    std::unordered_map<std::string, ProgressCallback> _progressCallbacks;
    std::unordered_map<std::string, CompletionCallback> _completionCallbacks;
    std::unordered_map<const Scene*, std::string> _sceneNameMap;

    bool _autoReleaseOnExit;
    mutable std::mutex _mutex;
};

NS_CC_END

#endif
