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

#include "renderer/CCTextureTracker.h"
#include "renderer/CCTexture2D.h"
#include "renderer/backend/Types.h"
#include "2d/CCSpriteFrame.h"
#include "2d/CCAnimation.h"
#include "2d/CCSprite.h"
#include "2d/CCNode.h"
#include "base/CCDirector.h"
#include "base/ccUtils.h"
#include "renderer/CCTextureCache.h"
#include "2d/CCSpriteFrameCache.h"
#include "2d/CCAnimationCache.h"

#include <sstream>
#include <iomanip>

NS_CC_BEGIN

TextureTracker* TextureTracker::s_instance = nullptr;

#if CC_DEBUG_TEXTURE_TRACKER_ENABLED

float TextureTrackInfo::getAgeInSeconds() const
{
    auto now = std::chrono::steady_clock::now();
    return std::chrono::duration_cast<std::chrono::milliseconds>(now - loadTime).count() / 1000.0f;
}

float TextureTrackInfo::getIdleTimeInSeconds() const
{
    auto now = std::chrono::steady_clock::now();
    return std::chrono::duration_cast<std::chrono::milliseconds>(now - lastUsedTime).count() / 1000.0f;
}

std::string TextureTrackInfo::getMemorySizeString() const
{
    return utils::getSizeString(memorySize);
}

std::string TextureTrackInfo::getSourceString() const
{
    switch (source)
    {
        case ResourceSource::FILE: return "File";
        case ResourceSource::IMAGE: return "Image";
        case ResourceSource::DATA: return "Data";
        case ResourceSource::STRING: return "String";
        default: return "Unknown";
    }
}

std::string TextureTrackInfo::getPixelFormatString() const
{
    switch (static_cast<int>(pixelFormat))
    {
        case static_cast<int>(backend::PixelFormat::AUTO): return "AUTO";
        case static_cast<int>(backend::PixelFormat::BGRA8888): return "BGRA8888";
        case static_cast<int>(backend::PixelFormat::RGBA8888): return "RGBA8888";
        case static_cast<int>(backend::PixelFormat::RGB888): return "RGB888";
        case static_cast<int>(backend::PixelFormat::RGB565): return "RGB565";
        case static_cast<int>(backend::PixelFormat::A8): return "A8";
        case static_cast<int>(backend::PixelFormat::I8): return "I8";
        case static_cast<int>(backend::PixelFormat::AI88): return "AI88";
        case static_cast<int>(backend::PixelFormat::RGBA4444): return "RGBA4444";
        case static_cast<int>(backend::PixelFormat::RGB5A1): return "RGB5A1";
        case static_cast<int>(backend::PixelFormat::PVRTC4): return "PVRTC4";
        case static_cast<int>(backend::PixelFormat::PVRTC4A): return "PVRTC4A";
        case static_cast<int>(backend::PixelFormat::PVRTC2): return "PVRTC2";
        case static_cast<int>(backend::PixelFormat::PVRTC2A): return "PVRTC2A";
        case static_cast<int>(backend::PixelFormat::ETC): return "ETC";
        case static_cast<int>(backend::PixelFormat::S3TC_DXT1): return "S3TC_DXT1";
        case static_cast<int>(backend::PixelFormat::S3TC_DXT3): return "S3TC_DXT3";
        case static_cast<int>(backend::PixelFormat::S3TC_DXT5): return "S3TC_DXT5";
        case static_cast<int>(backend::PixelFormat::ATC_RGB): return "ATC_RGB";
        case static_cast<int>(backend::PixelFormat::ATC_EXPLICIT_ALPHA): return "ATC_EXPLICIT_ALPHA";
        case static_cast<int>(backend::PixelFormat::ATC_INTERPOLATED_ALPHA): return "ATC_INTERPOLATED_ALPHA";
        case static_cast<int>(backend::PixelFormat::MTL_B5G6R5): return "MTL_B5G6R5";
        case static_cast<int>(backend::PixelFormat::MTL_BGR5A1): return "MTL_BGR5A1";
        case static_cast<int>(backend::PixelFormat::MTL_ABGR4): return "MTL_ABGR4";
        case static_cast<int>(backend::PixelFormat::D24S8): return "D24S8";
        default: return "Unknown";
    }
}

TextureTrackInfo::DuplicateType TextureTrackInfo::getDuplicateType() const
{
    if (instanceCount > 1)
        return DuplicateType::SAME_PATH_MULTI_INSTANCE;
    if (loadCount > 1)
        return DuplicateType::MULTI_PATH_SAME_RESOURCE;
    return DuplicateType::NONE;
}

std::string TextureTrackInfo::getDuplicateTypeString() const
{
    switch (getDuplicateType())
    {
        case DuplicateType::SAME_PATH_MULTI_INSTANCE: return "SamePath-MultiInstance";
        case DuplicateType::MULTI_PATH_SAME_RESOURCE: return "MultiPath-SameResource";
        default: return "None";
    }
}

float SpriteFrameTrackInfo::getAgeInSeconds() const
{
    auto now = std::chrono::steady_clock::now();
    return std::chrono::duration_cast<std::chrono::milliseconds>(now - loadTime).count() / 1000.0f;
}

float SpriteFrameTrackInfo::getIdleTimeInSeconds() const
{
    auto now = std::chrono::steady_clock::now();
    return std::chrono::duration_cast<std::chrono::milliseconds>(now - lastUsedTime).count() / 1000.0f;
}

float AnimationTrackInfo::getAgeInSeconds() const
{
    auto now = std::chrono::steady_clock::now();
    return std::chrono::duration_cast<std::chrono::milliseconds>(now - loadTime).count() / 1000.0f;
}

float AnimationTrackInfo::getIdleTimeInSeconds() const
{
    auto now = std::chrono::steady_clock::now();
    return std::chrono::duration_cast<std::chrono::milliseconds>(now - lastUsedTime).count() / 1000.0f;
}

std::string TrackerStats::getTotalMemoryString() const
{
    return utils::getSizeString(totalTextureMemory);
}

TextureTracker* TextureTracker::getInstance()
{
    if (s_instance == nullptr)
    {
        s_instance = new (std::nothrow) TextureTracker();
    }
    return s_instance;
}

void TextureTracker::destroyInstance()
{
    if (s_instance)
    {
        delete s_instance;
        s_instance = nullptr;
    }
}

TextureTracker::TextureTracker()
    : _enabled(true)
    , _longIdleThreshold(60.0f)
{
}

TextureTracker::~TextureTracker()
{
    clear();
}

void TextureTracker::setEnabled(bool enabled)
{
    _enabled = enabled;
}

bool TextureTracker::isEnabled() const
{
    return _enabled;
}

void TextureTracker::trackTextureLoad(const std::string& path, Texture2D* texture, ResourceSource source)
{
    if (!_enabled || !texture)
        return;

    auto now = std::chrono::steady_clock::now();
    auto it = _textureInfo.find(path);
    
    if (it != _textureInfo.end())
    {
        it->second.loadCount++;
        it->second.instanceCount++;
        it->second.lastUsedTime = now;
        it->second.retainCount = texture->getReferenceCount();
        it->second.memorySize = calculateTextureMemorySize(texture);
        it->second.width = texture->getPixelsWide();
        it->second.height = texture->getPixelsHigh();
        it->second.pixelFormat = texture->getPixelFormat();
        it->second.hasMipmaps = texture->hasMipmaps();
    }
    else
    {
        TextureTrackInfo info;
        info.filePath = path;
        info.source = source;
        info.texture = texture;
        info.loadTime = now;
        info.lastUsedTime = now;
        info.retainCount = texture->getReferenceCount();
        info.loadCount = 1;
        info.instanceCount = 1;
        info.memorySize = calculateTextureMemorySize(texture);
        info.width = texture->getPixelsWide();
        info.height = texture->getPixelsHigh();
        info.pixelFormat = texture->getPixelFormat();
        info.hasMipmaps = texture->hasMipmaps();
        
        _textureInfo[path] = info;
        _textureToPath[texture] = path;
    }
}

void TextureTracker::trackTextureCacheHit(const std::string& path, Texture2D* texture)
{
    if (!_enabled)
        return;

    auto it = _textureInfo.find(path);
    if (it != _textureInfo.end())
    {
        it->second.cacheHitCount++;
        it->second.lastUsedTime = std::chrono::steady_clock::now();
        if (texture)
        {
            it->second.retainCount = texture->getReferenceCount();
        }
    }
}

void TextureTracker::trackTextureRelease(Texture2D* texture)
{
    if (!_enabled || !texture)
        return;

    auto it = _textureToPath.find(texture);
    if (it != _textureToPath.end())
    {
        auto infoIt = _textureInfo.find(it->second);
        if (infoIt != _textureInfo.end())
        {
            infoIt->second.retainCount = texture->getReferenceCount();
        }
    }
}

void TextureTracker::trackTextureUse(const std::string& path)
{
    if (!_enabled)
        return;

    auto it = _textureInfo.find(path);
    if (it != _textureInfo.end())
    {
        it->second.lastUsedTime = std::chrono::steady_clock::now();
    }
}

void TextureTracker::trackSpriteFrameLoad(const std::string& name, SpriteFrame* frame, const std::string& plistFile)
{
    if (!_enabled || !frame)
        return;

    auto now = std::chrono::steady_clock::now();
    auto it = _spriteFrameInfo.find(name);
    
    if (it != _spriteFrameInfo.end())
    {
        it->second.lastUsedTime = now;
        it->second.retainCount = frame->getReferenceCount();
    }
    else
    {
        SpriteFrameTrackInfo info;
        info.name = name;
        info.plistFile = plistFile;
        info.spriteFrame = frame;
        info.loadTime = now;
        info.lastUsedTime = now;
        info.retainCount = frame->getReferenceCount();
        
        if (frame->getTexture())
        {
            auto texIt = _textureToPath.find(frame->getTexture());
            if (texIt != _textureToPath.end())
            {
                info.texturePath = texIt->second;
                updateTextureSpriteFrameRelation(texIt->second, name);
            }
        }
        
        _spriteFrameInfo[name] = info;
        _spriteFrameToName[frame] = name;
    }
}

void TextureTracker::trackSpriteFrameRelease(SpriteFrame* frame)
{
    if (!_enabled || !frame)
        return;

    auto it = _spriteFrameToName.find(frame);
    if (it != _spriteFrameToName.end())
    {
        auto infoIt = _spriteFrameInfo.find(it->second);
        if (infoIt != _spriteFrameInfo.end())
        {
            infoIt->second.retainCount = frame->getReferenceCount();
        }
    }
}

void TextureTracker::trackSpriteFrameUse(const std::string& name)
{
    if (!_enabled)
        return;

    auto it = _spriteFrameInfo.find(name);
    if (it != _spriteFrameInfo.end())
    {
        it->second.lastUsedTime = std::chrono::steady_clock::now();
        
        if (!it->second.texturePath.empty())
        {
            trackTextureUse(it->second.texturePath);
        }
    }
}

void TextureTracker::trackAnimationLoad(const std::string& name, Animation* animation)
{
    if (!_enabled || !animation)
        return;

    auto now = std::chrono::steady_clock::now();
    auto it = _animationInfo.find(name);
    
    if (it != _animationInfo.end())
    {
        it->second.lastUsedTime = now;
        it->second.retainCount = animation->getReferenceCount();
    }
    else
    {
        AnimationTrackInfo info;
        info.name = name;
        info.animation = animation;
        info.loadTime = now;
        info.lastUsedTime = now;
        info.retainCount = animation->getReferenceCount();
        
        auto& frames = animation->getFrames();
        for (const auto& frame : frames)
        {
            auto sfIt = _spriteFrameToName.find(frame->getSpriteFrame());
            if (sfIt != _spriteFrameToName.end())
            {
                info.spriteFrames.push_back(sfIt->second);
            }
        }
        
        if (!info.spriteFrames.empty())
        {
            updateAnimationSpriteFrameRelation(name, info.spriteFrames);
        }
        
        _animationInfo[name] = info;
        _animationToName[animation] = name;
    }
}

void TextureTracker::trackAnimationRelease(Animation* animation)
{
    if (!_enabled || !animation)
        return;

    auto it = _animationToName.find(animation);
    if (it != _animationToName.end())
    {
        auto infoIt = _animationInfo.find(it->second);
        if (infoIt != _animationInfo.end())
        {
            infoIt->second.retainCount = animation->getReferenceCount();
        }
    }
}

void TextureTracker::trackAnimationUse(const std::string& name)
{
    if (!_enabled)
        return;

    auto it = _animationInfo.find(name);
    if (it != _animationInfo.end())
    {
        it->second.lastUsedTime = std::chrono::steady_clock::now();
        
        for (const auto& frameName : it->second.spriteFrames)
        {
            trackSpriteFrameUse(frameName);
        }
    }
}

void TextureTracker::trackSpriteNode(Sprite* sprite)
{
    if (!_enabled || !sprite)
        return;

    auto sf = sprite->getSpriteFrame();
    if (!sf)
        return;

    auto sfIt = _spriteFrameToName.find(sf);
    if (sfIt == _spriteFrameToName.end())
        return;

    const std::string& frameName = sfIt->second;
    trackSpriteFrameUseByNode(frameName, sprite);
}

void TextureTracker::untrackSpriteNode(Sprite* sprite)
{
    if (!_enabled || !sprite)
        return;

    auto nodeIt = _nodeToSpriteFrames.find(sprite);
    if (nodeIt == _nodeToSpriteFrames.end())
        return;

    for (const auto& frameName : nodeIt->second)
    {
        removeNodeFromSpriteFrameInfo(sprite, frameName);

        auto sfIt = _spriteFrameInfo.find(frameName);
        if (sfIt != _spriteFrameInfo.end() && !sfIt->second.texturePath.empty())
        {
            removeNodeFromTextureInfo(sprite, sfIt->second.texturePath);
        }
    }

    _nodeToSpriteFrames.erase(nodeIt);
}

void TextureTracker::trackSpriteFrameUseByNode(const std::string& spriteFrameName, Node* node)
{
    if (!_enabled || !node)
        return;

    auto now = std::chrono::steady_clock::now();

    auto nodeIt = _nodeToSpriteFrames.find(node);
    if (nodeIt != _nodeToSpriteFrames.end())
    {
        nodeIt->second.insert(spriteFrameName);
    }
    else
    {
        _nodeToSpriteFrames[node] = {spriteFrameName};
    }

    auto sfIt = _spriteFrameInfo.find(spriteFrameName);
    if (sfIt != _spriteFrameInfo.end())
    {
        auto& refInfo = sfIt->second.referencingNodes[node];
        updateNodeReferenceInfo(refInfo, node);
        refInfo.lastUsedTime = now;

        if (!sfIt->second.texturePath.empty())
        {
            auto texIt = _textureInfo.find(sfIt->second.texturePath);
            if (texIt != _textureInfo.end())
            {
                auto& texRefInfo = texIt->second.referencingNodes[node];
                updateNodeReferenceInfo(texRefInfo, node);
                texRefInfo.lastUsedTime = now;
            }
        }
    }
}

void TextureTracker::trackAnimationPlay(const std::string& animationName, Node* target)
{
    if (!_enabled || !target)
        return;

    auto now = std::chrono::steady_clock::now();

    auto animIt = _animationInfo.find(animationName);
    if (animIt == _animationInfo.end())
        return;

    animIt->second.playCount++;
    animIt->second.lastUsedTime = now;

    auto& playInfo = animIt->second.playingInstances[target];
    updateNodeReferenceInfo(playInfo, target);
    playInfo.lastUsedTime = now;

    auto nodeIt = _nodeToAnimations.find(target);
    if (nodeIt != _nodeToAnimations.end())
    {
        nodeIt->second.insert(animationName);
    }
    else
    {
        _nodeToAnimations[target] = {animationName};
    }
}

void TextureTracker::trackAnimationStop(const std::string& animationName, Node* target)
{
    if (!_enabled || !target)
        return;

    auto animIt = _animationInfo.find(animationName);
    if (animIt != _animationInfo.end())
    {
        animIt->second.playingInstances.erase(target);
    }

    auto nodeIt = _nodeToAnimations.find(target);
    if (nodeIt != _nodeToAnimations.end())
    {
        nodeIt->second.erase(animationName);
        if (nodeIt->second.empty())
        {
            _nodeToAnimations.erase(nodeIt);
        }
    }
}

void TextureTracker::untrackAllByNode(Node* node)
{
    if (!node)
        return;

    auto nodeIt = _nodeToSpriteFrames.find(node);
    if (nodeIt != _nodeToSpriteFrames.end())
    {
        for (const auto& frameName : nodeIt->second)
        {
            auto sfIt = _spriteFrameInfo.find(frameName);
            if (sfIt != _spriteFrameInfo.end())
            {
                sfIt->second.referencingNodes.erase(node);
                if (!sfIt->second.texturePath.empty())
                {
                    auto texIt = _textureInfo.find(sfIt->second.texturePath);
                    if (texIt != _textureInfo.end())
                    {
                        texIt->second.referencingNodes.erase(node);
                    }
                }
            }
        }
        _nodeToSpriteFrames.erase(nodeIt);
    }

    auto animIt = _nodeToAnimations.find(node);
    if (animIt != _nodeToAnimations.end())
    {
        for (const auto& animName : animIt->second)
        {
            auto aIt = _animationInfo.find(animName);
            if (aIt != _animationInfo.end())
            {
                aIt->second.playingInstances.erase(node);
            }
        }
        _nodeToAnimations.erase(animIt);
    }
}

void TextureTracker::markNodeExitedScene(Node* node)
{
    if (!node)
        return;

    auto nodeIt = _nodeToSpriteFrames.find(node);
    if (nodeIt != _nodeToSpriteFrames.end())
    {
        for (const auto& frameName : nodeIt->second)
        {
            auto sfIt = _spriteFrameInfo.find(frameName);
            if (sfIt != _spriteFrameInfo.end())
            {
                auto refIt = sfIt->second.referencingNodes.find(node);
                if (refIt != sfIt->second.referencingNodes.end())
                {
                    refIt->second.isInCurrentScene = false;
                }
                if (!sfIt->second.texturePath.empty())
                {
                    auto texIt = _textureInfo.find(sfIt->second.texturePath);
                    if (texIt != _textureInfo.end())
                    {
                        auto texRefIt = texIt->second.referencingNodes.find(node);
                        if (texRefIt != texIt->second.referencingNodes.end())
                        {
                            texRefIt->second.isInCurrentScene = false;
                        }
                    }
                }
            }
        }
    }

    auto animIt = _nodeToAnimations.find(node);
    if (animIt != _nodeToAnimations.end())
    {
        for (const auto& animName : animIt->second)
        {
            auto aIt = _animationInfo.find(animName);
            if (aIt != _animationInfo.end())
            {
                auto playIt = aIt->second.playingInstances.find(node);
                if (playIt != aIt->second.playingInstances.end())
                {
                    playIt->second.isInCurrentScene = false;
                }
            }
        }
    }
}

void TextureTracker::clearAllNodeSceneMembership()
{
    for (auto& pair : _textureInfo)
    {
        for (auto& nodePair : pair.second.referencingNodes)
        {
            nodePair.second.isInCurrentScene = false;
        }
    }

    for (auto& pair : _spriteFrameInfo)
    {
        for (auto& nodePair : pair.second.referencingNodes)
        {
            nodePair.second.isInCurrentScene = false;
        }
    }

    for (auto& pair : _animationInfo)
    {
        for (auto& nodePair : pair.second.playingInstances)
        {
            nodePair.second.isInCurrentScene = false;
        }
    }
}

void TextureTracker::updateNodeSceneMembership()
{
    for (auto& pair : _textureInfo)
    {
        for (auto& nodePair : pair.second.referencingNodes)
        {
            nodePair.second.isInCurrentScene = isNodeInCurrentScene(nodePair.first);
        }
    }

    for (auto& pair : _spriteFrameInfo)
    {
        for (auto& nodePair : pair.second.referencingNodes)
        {
            nodePair.second.isInCurrentScene = isNodeInCurrentScene(nodePair.first);
        }
    }

    for (auto& pair : _animationInfo)
    {
        for (auto& nodePair : pair.second.playingInstances)
        {
            nodePair.second.isInCurrentScene = isNodeInCurrentScene(nodePair.first);
        }
    }
}

void TextureTracker::removeTextureByPath(const std::string& path)
{
    auto it = _textureInfo.find(path);
    if (it != _textureInfo.end())
    {
        if (it->second.texture)
        {
            _textureToPath.erase(it->second.texture);
        }
        _textureInfo.erase(it);
    }
}

void TextureTracker::removeSpriteFrameByName(const std::string& name)
{
    auto it = _spriteFrameInfo.find(name);
    if (it != _spriteFrameInfo.end())
    {
        if (!it->second.texturePath.empty())
        {
            auto texIt = _textureInfo.find(it->second.texturePath);
            if (texIt != _textureInfo.end())
            {
                texIt->second.spriteFrames.erase(name);
            }
        }
        if (it->second.spriteFrame)
        {
            _spriteFrameToName.erase(it->second.spriteFrame);
        }
        _spriteFrameInfo.erase(it);
    }
}

void TextureTracker::removeAnimationByName(const std::string& name)
{
    auto it = _animationInfo.find(name);
    if (it != _animationInfo.end())
    {
        for (const auto& frameName : it->second.spriteFrames)
        {
            auto sfIt = _spriteFrameInfo.find(frameName);
            if (sfIt != _spriteFrameInfo.end())
            {
                sfIt->second.animations.erase(name);
            }
            if (!sfIt->second.texturePath.empty())
            {
                auto texIt = _textureInfo.find(sfIt->second.texturePath);
                if (texIt != _textureInfo.end())
                {
                    texIt->second.animations.erase(name);
                }
            }
        }
        if (it->second.animation)
        {
            _animationToName.erase(it->second.animation);
        }
        _animationInfo.erase(it);
    }
}

const std::unordered_map<std::string, TextureTrackInfo>& TextureTracker::getTextureInfo() const
{
    return _textureInfo;
}

const std::unordered_map<std::string, SpriteFrameTrackInfo>& TextureTracker::getSpriteFrameInfo() const
{
    return _spriteFrameInfo;
}

const std::unordered_map<std::string, AnimationTrackInfo>& TextureTracker::getAnimationInfo() const
{
    return _animationInfo;
}

std::vector<std::string> TextureTracker::getDuplicateLoadedTextures() const
{
    std::vector<std::string> result;
    for (const auto& pair : _textureInfo)
    {
        if (pair.second.loadCount > 1 || pair.second.instanceCount > 1)
        {
            result.push_back(pair.first);
        }
    }
    return result;
}

std::vector<std::string> TextureTracker::getCurrentSceneDuplicateTextures() const
{
    std::vector<std::string> result;
    for (const auto& pair : _textureInfo)
    {
        if (pair.second.loadCount > 1 && pair.second.getCurrentSceneReferenceCount() > 0)
        {
            result.push_back(pair.first);
        }
    }
    return result;
}

std::vector<std::string> TextureTracker::getSamePathMultiInstanceTextures() const
{
    std::vector<std::string> result;
    for (const auto& pair : _textureInfo)
    {
        if (pair.second.instanceCount > 1)
        {
            result.push_back(pair.first);
        }
    }
    return result;
}

std::vector<std::string> TextureTracker::getMultiPathSameResourceTextures() const
{
    std::unordered_map<std::string, std::vector<std::string>> hashToPaths;
    for (const auto& pair : _textureInfo)
    {
        const auto& info = pair.second;
        if (info.width > 0 && info.height > 0)
        {
            char key[128];
            snprintf(key, sizeof(key), "%dx%d-%d-%s",
                info.width, info.height,
                static_cast<int>(info.pixelFormat),
                info.filePath.c_str());
            hashToPaths[key].push_back(pair.first);
        }
    }
    
    std::vector<std::string> result;
    for (const auto& pair : hashToPaths)
    {
        if (pair.second.size() > 1)
        {
            for (const auto& path : pair.second)
            {
                result.push_back(path);
            }
        }
    }
    return result;
}

std::vector<std::string> TextureTracker::getLongIdleTextures(float idleThresholdSeconds) const
{
    std::vector<std::string> result;
    for (const auto& pair : _textureInfo)
    {
        if (pair.second.getIdleTimeInSeconds() >= idleThresholdSeconds)
        {
            result.push_back(pair.first);
        }
    }
    return result;
}

std::vector<std::string> TextureTracker::getLongIdleSpriteFrames(float idleThresholdSeconds) const
{
    std::vector<std::string> result;
    for (const auto& pair : _spriteFrameInfo)
    {
        if (pair.second.getIdleTimeInSeconds() >= idleThresholdSeconds)
        {
            result.push_back(pair.first);
        }
    }
    return result;
}

std::vector<std::string> TextureTracker::getCurrentSceneLongIdleTextures(float idleThresholdSeconds) const
{
    std::vector<std::string> result;
    for (const auto& pair : _textureInfo)
    {
        if (pair.second.getIdleTimeInSeconds() >= idleThresholdSeconds && pair.second.getCurrentSceneReferenceCount() > 0)
        {
            result.push_back(pair.first);
        }
    }
    return result;
}

std::vector<std::string> TextureTracker::getCurrentSceneLongIdleSpriteFrames(float idleThresholdSeconds) const
{
    std::vector<std::string> result;
    for (const auto& pair : _spriteFrameInfo)
    {
        if (pair.second.getIdleTimeInSeconds() >= idleThresholdSeconds && pair.second.getCurrentSceneReferenceCount() > 0)
        {
            result.push_back(pair.first);
        }
    }
    return result;
}

TrackerStats TextureTracker::getStats() const
{
    TrackerStats stats;
    
    stats.textureCount = static_cast<int>(_textureInfo.size());
    stats.spriteFrameCount = static_cast<int>(_spriteFrameInfo.size());
    stats.animationCount = static_cast<int>(_animationInfo.size());
    
    for (const auto& pair : _textureInfo)
    {
        stats.totalTextureMemory += pair.second.memorySize;
        stats.totalCacheHits += pair.second.cacheHitCount;
        if (pair.second.loadCount > 1 || pair.second.instanceCount > 1)
        {
            stats.duplicateLoadCount++;
        }
        if (pair.second.instanceCount > 1)
        {
            stats.samePathMultiInstanceCount++;
        }
        if (pair.second.loadCount > 1 && pair.second.instanceCount <= 1)
        {
            stats.multiPathSameResourceCount++;
        }
        if (pair.second.getIdleTimeInSeconds() >= _longIdleThreshold)
        {
            stats.longIdleTextureCount++;
        }
        
        int sceneRefs = pair.second.getCurrentSceneReferenceCount();
        if (sceneRefs > 0)
        {
            stats.currentSceneTextureCount++;
            stats.currentSceneTextureMemory += pair.second.memorySize;
            if (pair.second.loadCount > 1 || pair.second.instanceCount > 1)
            {
                stats.currentSceneDuplicateCount++;
            }
        }
    }
    
    for (const auto& pair : _spriteFrameInfo)
    {
        if (pair.second.getIdleTimeInSeconds() >= _longIdleThreshold)
        {
            stats.longIdleSpriteFrameCount++;
        }
        if (pair.second.getCurrentSceneReferenceCount() > 0)
        {
            stats.currentSceneSpriteFrameCount++;
        }
    }
    
    for (const auto& pair : _animationInfo)
    {
        int playCount = pair.second.getCurrentScenePlayCount();
        if (playCount > 0)
        {
            stats.currentSceneAnimationCount++;
            stats.playingAnimationCount += playCount;
        }
    }
    
    stats.spriteNodeCount = static_cast<int>(_nodeToSpriteFrames.size());
    
    return stats;
}

std::string TextureTracker::getStatsString() const
{
    auto stats = getStats();
    std::stringstream ss;
    
    ss << "=== Texture Tracker Statistics ===\n";
    ss << "=== Global ===\n";
    ss << "Textures: " << stats.textureCount << "\n";
    ss << "SpriteFrames: " << stats.spriteFrameCount << "\n";
    ss << "Animations: " << stats.animationCount << "\n";
    ss << "Total Memory: " << stats.getTotalMemoryString() << "\n";
    ss << "Total Cache Hits: " << stats.totalCacheHits << "\n";
    ss << "Duplicate Loaded Textures: " << stats.duplicateLoadCount << "\n";
    ss << "Long Idle Textures: " << stats.longIdleTextureCount << "\n";
    ss << "Long Idle SpriteFrames: " << stats.longIdleSpriteFrameCount << "\n";
    ss << "\n=== Current Scene ===\n";
    ss << "Textures in Scene: " << stats.currentSceneTextureCount << "\n";
    ss << "Scene Texture Memory: " << stats.getCurrentSceneMemoryString() << "\n";
    ss << "SpriteFrames in Scene: " << stats.currentSceneSpriteFrameCount << "\n";
    ss << "Animations in Scene: " << stats.currentSceneAnimationCount << "\n";
    ss << "Scene Duplicates: " << stats.currentSceneDuplicateCount << "\n";
    ss << "Playing Animations: " << stats.playingAnimationCount << "\n";
    ss << "Sprite Nodes: " << stats.spriteNodeCount << "\n";
    
    return ss.str();
}

void TextureTracker::markTextureForRelease(const std::string& path)
{
    auto it = _textureInfo.find(path);
    if (it != _textureInfo.end())
    {
        it->second.isMarkedForRelease = true;
    }
}

void TextureTracker::markSpriteFrameForRelease(const std::string& name)
{
    auto it = _spriteFrameInfo.find(name);
    if (it != _spriteFrameInfo.end())
    {
        it->second.isMarkedForRelease = true;
    }
}

void TextureTracker::unmarkTextureForRelease(const std::string& path)
{
    auto it = _textureInfo.find(path);
    if (it != _textureInfo.end())
    {
        it->second.isMarkedForRelease = false;
    }
}

void TextureTracker::unmarkSpriteFrameForRelease(const std::string& name)
{
    auto it = _spriteFrameInfo.find(name);
    if (it != _spriteFrameInfo.end())
    {
        it->second.isMarkedForRelease = false;
    }
}

void TextureTracker::releaseMarkedResources()
{
    auto textureCache = Director::getInstance()->getTextureCache();
    auto spriteFrameCache = SpriteFrameCache::getInstance();
    
    std::vector<std::string> texturesToRemove;
    std::vector<std::string> framesToRemove;
    
    for (const auto& pair : _textureInfo)
    {
        if (pair.second.isMarkedForRelease)
        {
            texturesToRemove.push_back(pair.first);
        }
    }
    
    for (const auto& pair : _spriteFrameInfo)
    {
        if (pair.second.isMarkedForRelease)
        {
            framesToRemove.push_back(pair.first);
        }
    }
    
    for (const auto& name : framesToRemove)
    {
        spriteFrameCache->removeSpriteFrameByName(name);
        _spriteFrameInfo.erase(name);
    }
    
    for (const auto& path : texturesToRemove)
    {
        textureCache->removeTextureForKey(path);
        _textureInfo.erase(path);
    }
}

void TextureTracker::setLongIdleThreshold(float seconds)
{
    _longIdleThreshold = seconds;
}

float TextureTracker::getLongIdleThreshold() const
{
    return _longIdleThreshold;
}

void TextureTracker::forEachTexture(std::function<void(const TextureTrackInfo&)> callback) const
{
    for (const auto& pair : _textureInfo)
    {
        callback(pair.second);
    }
}

void TextureTracker::forEachSpriteFrame(std::function<void(const SpriteFrameTrackInfo&)> callback) const
{
    for (const auto& pair : _spriteFrameInfo)
    {
        callback(pair.second);
    }
}

void TextureTracker::forEachAnimation(std::function<void(const AnimationTrackInfo&)> callback) const
{
    for (const auto& pair : _animationInfo)
    {
        callback(pair.second);
    }
}

void TextureTracker::forEachCurrentSceneTexture(std::function<void(const TextureTrackInfo&)> callback) const
{
    for (const auto& pair : _textureInfo)
    {
        if (pair.second.getCurrentSceneReferenceCount() > 0)
        {
            callback(pair.second);
        }
    }
}

void TextureTracker::forEachCurrentSceneSpriteFrame(std::function<void(const SpriteFrameTrackInfo&)> callback) const
{
    for (const auto& pair : _spriteFrameInfo)
    {
        if (pair.second.getCurrentSceneReferenceCount() > 0)
        {
            callback(pair.second);
        }
    }
}

void TextureTracker::forEachCurrentSceneAnimation(std::function<void(const AnimationTrackInfo&)> callback) const
{
    for (const auto& pair : _animationInfo)
    {
        if (pair.second.getCurrentScenePlayCount() > 0)
        {
            callback(pair.second);
        }
    }
}

std::string TextureTracker::getNodePath(Node* node) const
{
    if (!node)
        return "";

    std::string path;
    Node* current = node;
    while (current)
    {
        std::string name = current->getName();
        if (name.empty())
        {
            char buf[64];
            snprintf(buf, sizeof(buf), "<%s_tag%d>", typeid(*current).name(), current->getTag());
            name = buf;
        }
        if (path.empty())
            path = name;
        else
            path = name + "/" + path;
        current = current->getParent();
    }
    return path;
}

bool TextureTracker::isNodeInCurrentScene(Node* node) const
{
    if (!node)
        return false;

    auto director = Director::getInstance();
    auto runningScene = director->getRunningScene();
    if (!runningScene)
        return false;

    Node* current = node;
    while (current)
    {
        if (current == runningScene)
            return true;
        current = current->getParent();
    }
    return false;
}

void TextureTracker::clear()
{
    _textureInfo.clear();
    _spriteFrameInfo.clear();
    _animationInfo.clear();
    _textureToPath.clear();
    _spriteFrameToName.clear();
    _animationToName.clear();
}

size_t TextureTracker::calculateTextureMemorySize(Texture2D* texture) const
{
    if (!texture)
        return 0;
    
    unsigned int bpp = texture->getBitsPerPixelForFormat();
    size_t baseSize = texture->getPixelsWide() * texture->getPixelsHigh() * bpp / 8;
    
    if (texture->hasMipmaps())
    {
        size_t mipSize = 0;
        int w = texture->getPixelsWide() / 2;
        int h = texture->getPixelsHigh() / 2;
        while (w > 0 || h > 0)
        {
            mipSize += w * h * bpp / 8;
            w /= 2;
            h /= 2;
        }
        baseSize += mipSize;
    }
    
    return baseSize;
}

void TextureTracker::updateTextureSpriteFrameRelation(const std::string& texturePath, const std::string& spriteFrameName)
{
    auto it = _textureInfo.find(texturePath);
    if (it != _textureInfo.end())
    {
        it->second.spriteFrames.insert(spriteFrameName);
    }
}

void TextureTracker::updateAnimationSpriteFrameRelation(const std::string& animationName, const std::vector<std::string>& frameNames)
{
    for (const auto& frameName : frameNames)
    {
        auto sfIt = _spriteFrameInfo.find(frameName);
        if (sfIt != _spriteFrameInfo.end())
        {
            sfIt->second.animations.insert(animationName);
            
            auto texIt = _textureInfo.find(sfIt->second.texturePath);
            if (texIt != _textureInfo.end())
            {
                texIt->second.animations.insert(animationName);
            }
        }
    }
}

void TextureTracker::removeNodeFromTextureInfo(Node* node, const std::string& texturePath)
{
    auto texIt = _textureInfo.find(texturePath);
    if (texIt != _textureInfo.end())
    {
        texIt->second.referencingNodes.erase(node);
    }
}

void TextureTracker::removeNodeFromSpriteFrameInfo(Node* node, const std::string& spriteFrameName)
{
    auto sfIt = _spriteFrameInfo.find(spriteFrameName);
    if (sfIt != _spriteFrameInfo.end())
    {
        sfIt->second.referencingNodes.erase(node);
    }
}

void TextureTracker::updateNodeReferenceInfo(NodeReferenceInfo& refInfo, Node* node)
{
    refInfo.node = node;
    refInfo.nodeName = node->getName();
    refInfo.nodeTag = node->getTag();
    refInfo.nodePath = getNodePath(node);
    refInfo.isInCurrentScene = isNodeInCurrentScene(node);
}

int TextureTrackInfo::getCurrentSceneReferenceCount() const
{
    int count = 0;
    for (const auto& pair : referencingNodes)
    {
        if (pair.second.isInCurrentScene)
            count++;
    }
    return count;
}

std::vector<std::string> TextureTrackInfo::getCurrentSceneNodePaths() const
{
    std::vector<std::string> paths;
    for (const auto& pair : referencingNodes)
    {
        if (pair.second.isInCurrentScene)
            paths.push_back(pair.second.nodePath);
    }
    return paths;
}

int SpriteFrameTrackInfo::getCurrentSceneReferenceCount() const
{
    int count = 0;
    for (const auto& pair : referencingNodes)
    {
        if (pair.second.isInCurrentScene)
            count++;
    }
    return count;
}

std::vector<std::string> SpriteFrameTrackInfo::getCurrentSceneNodePaths() const
{
    std::vector<std::string> paths;
    for (const auto& pair : referencingNodes)
    {
        if (pair.second.isInCurrentScene)
            paths.push_back(pair.second.nodePath);
    }
    return paths;
}

int AnimationTrackInfo::getCurrentScenePlayCount() const
{
    int count = 0;
    for (const auto& pair : playingInstances)
    {
        if (pair.second.isInCurrentScene)
            count++;
    }
    return count;
}

std::vector<std::string> AnimationTrackInfo::getCurrentScenePlayerPaths() const
{
    std::vector<std::string> paths;
    for (const auto& pair : playingInstances)
    {
        if (pair.second.isInCurrentScene)
            paths.push_back(pair.second.nodePath);
    }
    return paths;
}

std::string TrackerStats::getCurrentSceneMemoryString() const
{
    return utils::getSizeString(currentSceneTextureMemory);
}

#else // CC_DEBUG_TEXTURE_TRACKER_ENABLED

// Empty implementations when texture tracker is disabled - compile to nothing

float TextureTrackInfo::getAgeInSeconds() const { return 0.0f; }
float TextureTrackInfo::getIdleTimeInSeconds() const { return 0.0f; }
std::string TextureTrackInfo::getMemorySizeString() const { return ""; }
std::string TextureTrackInfo::getSourceString() const { return ""; }
std::string TextureTrackInfo::getPixelFormatString() const { return ""; }
TextureTrackInfo::DuplicateType TextureTrackInfo::getDuplicateType() const { return DuplicateType::NONE; }
std::string TextureTrackInfo::getDuplicateTypeString() const { return ""; }
int TextureTrackInfo::getCurrentSceneReferenceCount() const { return 0; }
std::vector<std::string> TextureTrackInfo::getCurrentSceneNodePaths() const { return {}; }

float SpriteFrameTrackInfo::getAgeInSeconds() const { return 0.0f; }
float SpriteFrameTrackInfo::getIdleTimeInSeconds() const { return 0.0f; }
int SpriteFrameTrackInfo::getCurrentSceneReferenceCount() const { return 0; }
std::vector<std::string> SpriteFrameTrackInfo::getCurrentSceneNodePaths() const { return {}; }

float AnimationTrackInfo::getAgeInSeconds() const { return 0.0f; }
float AnimationTrackInfo::getIdleTimeInSeconds() const { return 0.0f; }
int AnimationTrackInfo::getCurrentScenePlayCount() const { return 0; }
std::vector<std::string> AnimationTrackInfo::getCurrentScenePlayerPaths() const { return {}; }

std::string TrackerStats::getTotalMemoryString() const { return ""; }
std::string TrackerStats::getCurrentSceneMemoryString() const { return ""; }

const std::unordered_map<std::string, TextureTrackInfo> TextureTracker::_textureInfo;
const std::unordered_map<std::string, SpriteFrameTrackInfo> TextureTracker::_spriteFrameInfo;
const std::unordered_map<std::string, AnimationTrackInfo> TextureTracker::_animationInfo;

TextureTracker* TextureTracker::getInstance()
{
    if (s_instance == nullptr)
    {
        s_instance = new (std::nothrow) TextureTracker();
    }
    return s_instance;
}

void TextureTracker::destroyInstance()
{
    if (s_instance)
    {
        delete s_instance;
        s_instance = nullptr;
    }
}

TextureTracker::TextureTracker() {}
TextureTracker::~TextureTracker() {}
void TextureTracker::setEnabled(bool) {}
bool TextureTracker::isEnabled() const { return false; }

void TextureTracker::trackTextureLoad(const std::string&, Texture2D*, ResourceSource) {}
void TextureTracker::trackTextureCacheHit(const std::string&, Texture2D*) {}
void TextureTracker::trackTextureRelease(Texture2D*) {}
void TextureTracker::trackTextureUse(const std::string&) {}
void TextureTracker::trackSpriteFrameLoad(const std::string&, SpriteFrame*, const std::string&) {}
void TextureTracker::trackSpriteFrameRelease(SpriteFrame*) {}
void TextureTracker::trackSpriteFrameUse(const std::string&) {}
void TextureTracker::trackAnimationLoad(const std::string&, Animation*) {}
void TextureTracker::trackAnimationRelease(Animation*) {}
void TextureTracker::trackAnimationUse(const std::string&) {}
void TextureTracker::trackSpriteNode(Sprite*) {}
void TextureTracker::untrackSpriteNode(Sprite*) {}
void TextureTracker::trackSpriteFrameUseByNode(const std::string&, Node*) {}
void TextureTracker::trackAnimationPlay(const std::string&, Node*) {}
void TextureTracker::trackAnimationStop(const std::string&, Node*) {}
void TextureTracker::untrackAllByNode(Node*) {}
void TextureTracker::markNodeExitedScene(Node*) {}
void TextureTracker::clearAllNodeSceneMembership() {}
void TextureTracker::updateNodeSceneMembership() {}
void TextureTracker::removeTextureByPath(const std::string&) {}
void TextureTracker::removeSpriteFrameByName(const std::string&) {}
void TextureTracker::removeAnimationByName(const std::string&) {}

const std::unordered_map<std::string, TextureTrackInfo>& TextureTracker::getTextureInfo() const { return _textureInfo; }
const std::unordered_map<std::string, SpriteFrameTrackInfo>& TextureTracker::getSpriteFrameInfo() const { return _spriteFrameInfo; }
const std::unordered_map<std::string, AnimationTrackInfo>& TextureTracker::getAnimationInfo() const { return _animationInfo; }

std::vector<std::string> TextureTracker::getDuplicateLoadedTextures() const { return {}; }
std::vector<std::string> TextureTracker::getCurrentSceneDuplicateTextures() const { return {}; }
std::vector<std::string> TextureTracker::getSamePathMultiInstanceTextures() const { return {}; }
std::vector<std::string> TextureTracker::getMultiPathSameResourceTextures() const { return {}; }
std::vector<std::string> TextureTracker::getLongIdleTextures(float) const { return {}; }
std::vector<std::string> TextureTracker::getLongIdleSpriteFrames(float) const { return {}; }
std::vector<std::string> TextureTracker::getCurrentSceneLongIdleTextures(float) const { return {}; }
std::vector<std::string> TextureTracker::getCurrentSceneLongIdleSpriteFrames(float) const { return {}; }

TrackerStats TextureTracker::getStats() const { return {}; }
std::string TextureTracker::getStatsString() const { return ""; }

void TextureTracker::markTextureForRelease(const std::string&) {}
void TextureTracker::markSpriteFrameForRelease(const std::string&) {}
void TextureTracker::unmarkTextureForRelease(const std::string&) {}
void TextureTracker::unmarkSpriteFrameForRelease(const std::string&) {}
void TextureTracker::releaseMarkedResources() {}
void TextureTracker::setLongIdleThreshold(float) {}
float TextureTracker::getLongIdleThreshold() const { return 60.0f; }
void TextureTracker::forEachTexture(std::function<void(const TextureTrackInfo&)>) const {}
void TextureTracker::forEachSpriteFrame(std::function<void(const SpriteFrameTrackInfo&)>) const {}
void TextureTracker::forEachAnimation(std::function<void(const AnimationTrackInfo&)>) const {}
void TextureTracker::forEachCurrentSceneTexture(std::function<void(const TextureTrackInfo&)>) const {}
void TextureTracker::forEachCurrentSceneSpriteFrame(std::function<void(const SpriteFrameTrackInfo&)>) const {}
void TextureTracker::forEachCurrentSceneAnimation(std::function<void(const AnimationTrackInfo&)>) const {}

std::string TextureTracker::getNodePath(Node*) const { return ""; }
bool TextureTracker::isNodeInCurrentScene(Node*) const { return false; }
void TextureTracker::clear() {}

#endif // CC_DEBUG_TEXTURE_TRACKER_ENABLED

NS_CC_END
