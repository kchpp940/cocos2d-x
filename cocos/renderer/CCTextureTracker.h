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

#ifndef __CC_TEXTURE_TRACKER_H__
#define __CC_TEXTURE_TRACKER_H__

#include <string>
#include <unordered_map>
#include <unordered_set>
#include <vector>
#include <chrono>
#include <functional>

#include "base/CCRef.h"
#include "math/CCGeometry.h"
#include "platform/CCPlatformMacros.h"

NS_CC_BEGIN

namespace backend {
    enum class PixelFormat;
}

class Texture2D;
class SpriteFrame;
class Animation;
class Node;
class Sprite;

enum class ResourceSource
{
    FILE = 0,
    IMAGE = 1,
    DATA = 2,
    STRING = 3,
    UNKNOWN = 4
};

struct NodeReferenceInfo
{
    Node* node;
    std::string nodeName;
    int nodeTag;
    std::string nodePath;
    std::chrono::steady_clock::time_point lastUsedTime;
    bool isInCurrentScene;

    NodeReferenceInfo()
        : node(nullptr)
        , nodeTag(0)
        , isInCurrentScene(false)
    {}
};

struct TextureTrackInfo
{
    enum class DuplicateType
    {
        NONE = 0,
        SAME_PATH_MULTI_INSTANCE = 1,
        MULTI_PATH_SAME_RESOURCE = 2
    };

    std::string filePath;
    ResourceSource source;
    size_t memorySize;
    int width;
    int height;
    backend::PixelFormat pixelFormat;
    std::chrono::steady_clock::time_point loadTime;
    std::chrono::steady_clock::time_point lastUsedTime;
    std::unordered_set<std::string> spriteFrames;
    std::unordered_set<std::string> animations;
    std::unordered_map<Node*, NodeReferenceInfo> referencingNodes;
    int retainCount;
    int cacheHitCount;
    int loadCount;
    int instanceCount;
    bool isMarkedForRelease;
    bool hasMipmaps;
    Texture2D* texture;

    TextureTrackInfo()
        : source(ResourceSource::UNKNOWN)
        , memorySize(0)
        , width(0)
        , height(0)
        , pixelFormat(static_cast<backend::PixelFormat>(2))
        , retainCount(0)
        , cacheHitCount(0)
        , loadCount(0)
        , instanceCount(0)
        , isMarkedForRelease(false)
        , hasMipmaps(false)
        , texture(nullptr)
    {}

    float getAgeInSeconds() const;
    float getIdleTimeInSeconds() const;
    std::string getMemorySizeString() const;
    std::string getSourceString() const;
    std::string getPixelFormatString() const;
    DuplicateType getDuplicateType() const;
    std::string getDuplicateTypeString() const;
    int getCurrentSceneReferenceCount() const;
    std::vector<std::string> getCurrentSceneNodePaths() const;
};

struct SpriteFrameTrackInfo
{
    std::string name;
    std::string texturePath;
    std::string plistFile;
    Rect rect;
    std::chrono::steady_clock::time_point loadTime;
    std::chrono::steady_clock::time_point lastUsedTime;
    std::unordered_set<std::string> animations;
    std::unordered_map<Node*, NodeReferenceInfo> referencingNodes;
    int retainCount;
    bool isMarkedForRelease;
    SpriteFrame* spriteFrame;

    SpriteFrameTrackInfo()
        : rect(Rect::ZERO)
        , retainCount(0)
        , isMarkedForRelease(false)
        , spriteFrame(nullptr)
    {}

    float getAgeInSeconds() const;
    float getIdleTimeInSeconds() const;
    int getCurrentSceneReferenceCount() const;
    std::vector<std::string> getCurrentSceneNodePaths() const;
};

struct AnimationTrackInfo
{
    std::string name;
    std::vector<std::string> spriteFrames;
    std::chrono::steady_clock::time_point loadTime;
    std::chrono::steady_clock::time_point lastUsedTime;
    std::unordered_map<Node*, NodeReferenceInfo> playingInstances;
    int retainCount;
    int playCount;
    Animation* animation;

    AnimationTrackInfo()
        : retainCount(0)
        , playCount(0)
        , animation(nullptr)
    {}

    float getAgeInSeconds() const;
    float getIdleTimeInSeconds() const;
    int getCurrentScenePlayCount() const;
    std::vector<std::string> getCurrentScenePlayerPaths() const;
};

struct TrackerStats
{
    size_t totalTextureMemory;
    size_t currentSceneTextureMemory;
    int textureCount;
    int currentSceneTextureCount;
    int spriteFrameCount;
    int currentSceneSpriteFrameCount;
    int animationCount;
    int currentSceneAnimationCount;
    int totalCacheHits;
    int duplicateLoadCount;
    int samePathMultiInstanceCount;
    int multiPathSameResourceCount;
    int currentSceneDuplicateCount;
    int longIdleTextureCount;
    int longIdleSpriteFrameCount;
    int spriteNodeCount;
    int playingAnimationCount;

    TrackerStats()
        : totalTextureMemory(0)
        , currentSceneTextureMemory(0)
        , textureCount(0)
        , currentSceneTextureCount(0)
        , spriteFrameCount(0)
        , currentSceneSpriteFrameCount(0)
        , animationCount(0)
        , currentSceneAnimationCount(0)
        , totalCacheHits(0)
        , duplicateLoadCount(0)
        , samePathMultiInstanceCount(0)
        , multiPathSameResourceCount(0)
        , currentSceneDuplicateCount(0)
        , longIdleTextureCount(0)
        , longIdleSpriteFrameCount(0)
        , spriteNodeCount(0)
        , playingAnimationCount(0)
    {}

    std::string getTotalMemoryString() const;
    std::string getCurrentSceneMemoryString() const;
};

class CC_DLL TextureTracker
{
public:
    static TextureTracker* getInstance();
    static void destroyInstance();

    void setEnabled(bool enabled);
    bool isEnabled() const;

    void trackTextureLoad(const std::string& path, Texture2D* texture, ResourceSource source = ResourceSource::FILE);
    void trackTextureCacheHit(const std::string& path, Texture2D* texture);
    void trackTextureRelease(Texture2D* texture);
    void trackTextureUse(const std::string& path);

    void trackSpriteFrameLoad(const std::string& name, SpriteFrame* frame, const std::string& plistFile = "");
    void trackSpriteFrameRelease(SpriteFrame* frame);
    void trackSpriteFrameUse(const std::string& name);

    void trackAnimationLoad(const std::string& name, Animation* animation);
    void trackAnimationRelease(Animation* animation);
    void trackAnimationUse(const std::string& name);

    void trackSpriteNode(Sprite* sprite);
    void untrackSpriteNode(Sprite* sprite);
    void trackSpriteFrameUseByNode(const std::string& spriteFrameName, Node* node);

    void trackAnimationPlay(const std::string& animationName, Node* target);
    void trackAnimationStop(const std::string& animationName, Node* target);

    void untrackAllByNode(Node* node);
    void markNodeExitedScene(Node* node);
    void clearAllNodeSceneMembership();

    void removeTextureByPath(const std::string& path);
    void removeSpriteFrameByName(const std::string& name);
    void removeAnimationByName(const std::string& name);

    void updateNodeSceneMembership();

    const std::unordered_map<std::string, TextureTrackInfo>& getTextureInfo() const;
    const std::unordered_map<std::string, SpriteFrameTrackInfo>& getSpriteFrameInfo() const;
    const std::unordered_map<std::string, AnimationTrackInfo>& getAnimationInfo() const;

    std::vector<std::string> getDuplicateLoadedTextures() const;
    std::vector<std::string> getCurrentSceneDuplicateTextures() const;
    std::vector<std::string> getSamePathMultiInstanceTextures() const;
    std::vector<std::string> getMultiPathSameResourceTextures() const;
    std::vector<std::string> getLongIdleTextures(float idleThresholdSeconds = 60.0f) const;
    std::vector<std::string> getLongIdleSpriteFrames(float idleThresholdSeconds = 60.0f) const;
    std::vector<std::string> getCurrentSceneLongIdleTextures(float idleThresholdSeconds = 60.0f) const;
    std::vector<std::string> getCurrentSceneLongIdleSpriteFrames(float idleThresholdSeconds = 60.0f) const;

    TrackerStats getStats() const;
    std::string getStatsString() const;
    std::string getDetailedReport() const;

    void markTextureForRelease(const std::string& path);
    void markSpriteFrameForRelease(const std::string& name);
    void unmarkTextureForRelease(const std::string& path);
    void unmarkSpriteFrameForRelease(const std::string& name);
    void releaseMarkedResources();

    void setLongIdleThreshold(float seconds);
    float getLongIdleThreshold() const;

    void forEachTexture(std::function<void(const TextureTrackInfo&)> callback) const;
    void forEachSpriteFrame(std::function<void(const SpriteFrameTrackInfo&)> callback) const;
    void forEachAnimation(std::function<void(const AnimationTrackInfo&)> callback) const;

    void forEachCurrentSceneTexture(std::function<void(const TextureTrackInfo&)> callback) const;
    void forEachCurrentSceneSpriteFrame(std::function<void(const SpriteFrameTrackInfo&)> callback) const;
    void forEachCurrentSceneAnimation(std::function<void(const AnimationTrackInfo&)> callback) const;

    std::string getNodePath(Node* node) const;
    bool isNodeInCurrentScene(Node* node) const;

    void clear();

private:
    TextureTracker();
    ~TextureTracker();

    static TextureTracker* s_instance;
#if CC_DEBUG_TEXTURE_TRACKER_ENABLED
    bool _enabled;
    float _longIdleThreshold;

    std::unordered_map<std::string, TextureTrackInfo> _textureInfo;
    std::unordered_map<std::string, SpriteFrameTrackInfo> _spriteFrameInfo;
    std::unordered_map<std::string, AnimationTrackInfo> _animationInfo;
    std::unordered_map<Texture2D*, std::string> _textureToPath;
    std::unordered_map<SpriteFrame*, std::string> _spriteFrameToName;
    std::unordered_map<Animation*, std::string> _animationToName;

    std::unordered_map<Node*, std::unordered_set<std::string>> _nodeToSpriteFrames;
    std::unordered_map<Node*, std::unordered_set<std::string>> _nodeToAnimations;

    size_t calculateTextureMemorySize(Texture2D* texture) const;
    void updateTextureSpriteFrameRelation(const std::string& texturePath, const std::string& spriteFrameName);
    void updateAnimationSpriteFrameRelation(const std::string& animationName, const std::vector<std::string>& frameNames);
    void removeNodeFromTextureInfo(Node* node, const std::string& texturePath);
    void removeNodeFromSpriteFrameInfo(Node* node, const std::string& spriteFrameName);
    void updateNodeReferenceInfo(NodeReferenceInfo& refInfo, Node* node);
#else
    // When disabled, provide empty implementations that compile to nothing
    static const bool _enabled = false;
    static constexpr float _longIdleThreshold = 60.0f;
    static const std::unordered_map<std::string, TextureTrackInfo> _textureInfo;
    static const std::unordered_map<std::string, SpriteFrameTrackInfo> _spriteFrameInfo;
    static const std::unordered_map<std::string, AnimationTrackInfo> _animationInfo;
#endif
};

NS_CC_END

#endif // __CC_TEXTURE_TRACKER_H__
