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

#include "renderer/CCTextureDebugPanel.h"
#include "base/CCDirector.h"
#include "base/ccUtils.h"
#include "base/CCEventListenerKeyboard.h"
#include "base/CCEventDispatcher.h"

#include <sstream>
#include <iomanip>
#include <algorithm>

NS_CC_BEGIN

TextureDebugPanel* TextureDebugPanel::s_instance = nullptr;

TextureDebugPanel* TextureDebugPanel::getInstance()
{
    if (s_instance == nullptr)
    {
        s_instance = new (std::nothrow) TextureDebugPanel();
    }
    return s_instance;
}

void TextureDebugPanel::destroyInstance()
{
    if (s_instance)
    {
        delete s_instance;
        s_instance = nullptr;
    }
}

TextureDebugPanel::TextureDebugPanel()
    : _enabled(true)
    , _visible(false)
    , _autoRefresh(true)
    , _highlightDuplicates(true)
    , _highlightLeaks(true)
    , _filterByScene(false)
    , _refreshInterval(1.0f)
    , _lastRefreshTime(0.0f)
    , _currentTab(TabType::OVERVIEW)
    , _sortType(SortType::BY_MEMORY)
    , _sortAscending(false)
    , _minMemoryFilter(0.0f)
    , _needsRefresh(true)
    , _keyboardListener(nullptr)
{
    _panelRect.x = 10;
    _panelRect.y = 10;
    _panelRect.width = 500;
    _panelRect.height = 350;

    _keyboardListener = EventListenerKeyboard::create();
    _keyboardListener->onKeyPressed = CC_CALLBACK_2(TextureDebugPanel::onKeyPressed, this);
    Director::getInstance()->getEventDispatcher()->addEventListenerWithFixedPriority(_keyboardListener, 1);
}

TextureDebugPanel::~TextureDebugPanel()
{
    if (_keyboardListener)
    {
        Director::getInstance()->getEventDispatcher()->removeEventListener(_keyboardListener);
        _keyboardListener = nullptr;
    }
}

bool TextureDebugPanel::onKeyPressed(EventKeyboard::KeyCode keyCode, Event* event)
{
    if (!_enabled)
        return false;

    bool ctrlPressed = false;
    bool shiftPressed = false;
    
    switch (keyCode)
    {
        case EventKeyboard::KeyCode::KEY_F1:
            toggleVisibility();
            CCLOG("Texture Debug Panel: %s", _visible ? "SHOWN" : "HIDDEN");
            return true;
            
        case EventKeyboard::KeyCode::KEY_F2:
            if (_visible)
            {
                int tab = static_cast<int>(_currentTab);
                tab = (tab + 1) % 9;
                setCurrentTab(static_cast<TabType>(tab));
                CCLOG("Texture Debug Panel: Tab %d", tab);
            }
            return true;
            
        case EventKeyboard::KeyCode::KEY_F3:
            if (_visible)
            {
                _highlightDuplicates = !_highlightDuplicates;
                CCLOG("Texture Debug Panel: Highlight Duplicates %s", _highlightDuplicates ? "ON" : "OFF");
                _needsRefresh = true;
            }
            return true;
            
        case EventKeyboard::KeyCode::KEY_F4:
            if (_visible)
            {
                _highlightLeaks = !_highlightLeaks;
                CCLOG("Texture Debug Panel: Highlight Leaks %s", _highlightLeaks ? "ON" : "OFF");
                _needsRefresh = true;
            }
            return true;
            
        case EventKeyboard::KeyCode::KEY_F5:
            if (_visible)
            {
                refresh();
                CCLOG("Texture Debug Panel: Refreshed");
            }
            return true;
            
        default:
            break;
    }
    
    return false;
}

void TextureDebugPanel::setEnabled(bool enabled)
{
    _enabled = enabled;
}

bool TextureDebugPanel::isEnabled() const
{
    return _enabled;
}

void TextureDebugPanel::setVisible(bool visible)
{
    _visible = visible;
    if (_visible)
    {
        _needsRefresh = true;
    }
}

bool TextureDebugPanel::isVisible() const
{
    return _visible;
}

void TextureDebugPanel::toggleVisibility()
{
    setVisible(!_visible);
}

void TextureDebugPanel::setCurrentTab(TabType tab)
{
    _currentTab = tab;
    _needsRefresh = true;
}

TextureDebugPanel::TabType TextureDebugPanel::getCurrentTab() const
{
    return _currentTab;
}

void TextureDebugPanel::setPanelRect(const PanelRect& rect)
{
    _panelRect = rect;
}

TextureDebugPanel::PanelRect TextureDebugPanel::getPanelRect() const
{
    return _panelRect;
}

void TextureDebugPanel::refresh()
{
    _needsRefresh = true;
}

void TextureDebugPanel::setAutoRefresh(bool enabled)
{
    _autoRefresh = enabled;
}

bool TextureDebugPanel::isAutoRefresh() const
{
    return _autoRefresh;
}

void TextureDebugPanel::setRefreshInterval(float seconds)
{
    _refreshInterval = seconds;
}

float TextureDebugPanel::getRefreshInterval() const
{
    return _refreshInterval;
}

void TextureDebugPanel::highlightDuplicates(bool highlight)
{
    _highlightDuplicates = highlight;
}

bool TextureDebugPanel::isHighlightDuplicates() const
{
    return _highlightDuplicates;
}

void TextureDebugPanel::highlightLeaks(bool highlight)
{
    _highlightLeaks = highlight;
}

bool TextureDebugPanel::isHighlightLeaks() const
{
    return _highlightLeaks;
}

void TextureDebugPanel::markSelectedForRelease()
{
    auto tracker = TextureTracker::getInstance();
    
    for (const auto& path : _selectedTextures)
    {
        tracker->markTextureForRelease(path);
    }
    
    for (const auto& name : _selectedSpriteFrames)
    {
        tracker->markSpriteFrameForRelease(name);
    }
}

void TextureDebugPanel::releaseMarkedResources()
{
    auto tracker = TextureTracker::getInstance();
    tracker->releaseMarkedResources();
    
    _selectedTextures.clear();
    _selectedSpriteFrames.clear();
    _needsRefresh = true;
}

const std::vector<std::string>& TextureDebugPanel::getSelectedTextures() const
{
    return _selectedTextures;
}

const std::vector<std::string>& TextureDebugPanel::getSelectedSpriteFrames() const
{
    return _selectedSpriteFrames;
}

void TextureDebugPanel::selectTexture(const std::string& path)
{
    auto it = std::find(_selectedTextures.begin(), _selectedTextures.end(), path);
    if (it == _selectedTextures.end())
    {
        _selectedTextures.push_back(path);
    }
}

void TextureDebugPanel::deselectTexture(const std::string& path)
{
    auto it = std::find(_selectedTextures.begin(), _selectedTextures.end(), path);
    if (it != _selectedTextures.end())
    {
        _selectedTextures.erase(it);
    }
}

void TextureDebugPanel::clearTextureSelection()
{
    _selectedTextures.clear();
}

void TextureDebugPanel::selectSpriteFrame(const std::string& name)
{
    auto it = std::find(_selectedSpriteFrames.begin(), _selectedSpriteFrames.end(), name);
    if (it == _selectedSpriteFrames.end())
    {
        _selectedSpriteFrames.push_back(name);
    }
}

void TextureDebugPanel::deselectSpriteFrame(const std::string& name)
{
    auto it = std::find(_selectedSpriteFrames.begin(), _selectedSpriteFrames.end(), name);
    if (it != _selectedSpriteFrames.end())
    {
        _selectedSpriteFrames.erase(it);
    }
}

void TextureDebugPanel::clearSpriteFrameSelection()
{
    _selectedSpriteFrames.clear();
}

std::string TextureDebugPanel::getSelectedTextureInfo() const
{
    if (_selectedTextures.empty())
        return "";
    
    auto tracker = TextureTracker::getInstance();
    auto& textureInfo = tracker->getTextureInfo();
    
    std::stringstream ss;
    for (const auto& path : _selectedTextures)
    {
        auto it = textureInfo.find(path);
        if (it != textureInfo.end())
        {
            const auto& info = it->second;
            ss << "Texture: " << info.filePath << "\n";
            ss << "  Source: " << info.getSourceString() << "\n";
            ss << "  Size: " << info.width << "x" << info.height << "\n";
            ss << "  Memory: " << info.getMemorySizeString() << "\n";
            ss << "  Age: " << std::fixed << std::setprecision(1) << info.getAgeInSeconds() << "s\n";
            ss << "  Idle: " << std::fixed << std::setprecision(1) << info.getIdleTimeInSeconds() << "s\n";
            ss << "  Retain Count: " << info.retainCount << "\n";
            ss << "  Load Count: " << info.loadCount << "\n";
            ss << "  Cache Hits: " << info.cacheHitCount << "\n";
            ss << "  SpriteFrames (" << info.spriteFrames.size() << "):\n";
            for (const auto& sf : info.spriteFrames)
            {
                ss << "    - " << sf << "\n";
            }
            ss << "  Animations (" << info.animations.size() << "):\n";
            for (const auto& anim : info.animations)
            {
                ss << "    - " << anim << "\n";
            }
            ss << "\n";
        }
    }
    
    return ss.str();
}

std::string TextureDebugPanel::getSelectedSpriteFrameInfo() const
{
    if (_selectedSpriteFrames.empty())
        return "";
    
    auto tracker = TextureTracker::getInstance();
    auto& spriteFrameInfo = tracker->getSpriteFrameInfo();
    
    std::stringstream ss;
    for (const auto& name : _selectedSpriteFrames)
    {
        auto it = spriteFrameInfo.find(name);
        if (it != spriteFrameInfo.end())
        {
            const auto& info = it->second;
            ss << "SpriteFrame: " << info.name << "\n";
            ss << "  Texture: " << info.texturePath << "\n";
            ss << "  Plist: " << info.plistFile << "\n";
            ss << "  Rect: " << info.rect.origin.x << "," << info.rect.origin.y << " " << info.rect.size.width << "x" << info.rect.size.height << "\n";
            ss << "  Age: " << std::fixed << std::setprecision(1) << info.getAgeInSeconds() << "s\n";
            ss << "  Idle: " << std::fixed << std::setprecision(1) << info.getIdleTimeInSeconds() << "s\n";
            ss << "  Retain Count: " << info.retainCount << "\n";
            ss << "  Animations (" << info.animations.size() << "):\n";
            for (const auto& anim : info.animations)
            {
                ss << "    - " << anim << "\n";
            }
            ss << "\n";
        }
    }
    
    return ss.str();
}

float TextureDebugPanel::getMinMemoryFilter() const
{
    return _minMemoryFilter;
}

void TextureDebugPanel::setMinMemoryFilter(float minMB)
{
    _minMemoryFilter = minMB;
    _needsRefresh = true;
}

std::string TextureDebugPanel::getSearchFilter() const
{
    return _searchFilter;
}

void TextureDebugPanel::setSearchFilter(const std::string& filter)
{
    _searchFilter = filter;
    _needsRefresh = true;
}

void TextureDebugPanel::setSortType(SortType type)
{
    _sortType = type;
    _needsRefresh = true;
}

TextureDebugPanel::SortType TextureDebugPanel::getSortType() const
{
    return _sortType;
}

void TextureDebugPanel::setSortAscending(bool ascending)
{
    _sortAscending = ascending;
    _needsRefresh = true;
}

bool TextureDebugPanel::isSortAscending() const
{
    return _sortAscending;
}

void TextureDebugPanel::setFilterByScene(bool enable)
{
    _filterByScene = enable;
    _needsRefresh = true;
}

bool TextureDebugPanel::isFilterByScene() const
{
    return _filterByScene;
}

void TextureDebugPanel::updateNodeSceneMembership()
{
    auto tracker = TextureTracker::getInstance();
    tracker->updateNodeSceneMembership();
}

void TextureDebugPanel::render()
{
    if (!_enabled || !_visible)
        return;
    
    CCLOG("=== Texture Debug Panel (Tab: %d) ===", static_cast<int>(_currentTab));
    
    auto tracker = TextureTracker::getInstance();
    tracker->updateNodeSceneMembership();
    
    switch (_currentTab)
    {
        case TabType::OVERVIEW:
            renderOverviewTab();
            break;
        case TabType::TEXTURES:
            renderTexturesTab();
            break;
        case TabType::SPRITEFRAMES:
            renderSpriteFramesTab();
            break;
        case TabType::ANIMATIONS:
            renderAnimationsTab();
            break;
        case TabType::DUPLICATES:
            renderDuplicatesTab();
            break;
        case TabType::LEAKS:
            renderLeaksTab();
            break;
        case TabType::SCENE_TEXTURES:
            renderSceneTexturesTab();
            break;
        case TabType::SCENE_SPRITEFRAMES:
            renderSceneSpriteFramesTab();
            break;
        case TabType::SCENE_ANIMATIONS:
            renderSceneAnimationsTab();
            break;
    }
}

void TextureDebugPanel::renderOverviewTab()
{
    auto tracker = TextureTracker::getInstance();
    auto stats = tracker->getStats();
    
    CCLOG("=== Texture Tracker Statistics ===");
    CCLOG("=== Global ===");
    CCLOG("Textures: %d", stats.textureCount);
    CCLOG("SpriteFrames: %d", stats.spriteFrameCount);
    CCLOG("Animations: %d", stats.animationCount);
    CCLOG("Total Memory: %s", stats.getTotalMemoryString().c_str());
    CCLOG("Total Cache Hits: %d", stats.totalCacheHits);
    CCLOG("Duplicate Loaded Textures: %d", stats.duplicateLoadCount);
    CCLOG("  - Same Path Multi-Instance: %d", stats.samePathMultiInstanceCount);
    CCLOG("  - Multi Path Same Resource: %d", stats.multiPathSameResourceCount);
    CCLOG("Long Idle Textures: %d", stats.longIdleTextureCount);
    CCLOG("Long Idle SpriteFrames: %d", stats.longIdleSpriteFrameCount);
    
    CCLOG("\n=== Current Scene ===");
    CCLOG("Textures in Scene: %d", stats.currentSceneTextureCount);
    CCLOG("Scene Texture Memory: %s", stats.getCurrentSceneMemoryString().c_str());
    CCLOG("SpriteFrames in Scene: %d", stats.currentSceneSpriteFrameCount);
    CCLOG("Animations in Scene: %d", stats.currentSceneAnimationCount);
    CCLOG("Scene Duplicates: %d", stats.currentSceneDuplicateCount);
    CCLOG("Playing Animations: %d", stats.playingAnimationCount);
    CCLOG("Sprite Nodes: %d", stats.spriteNodeCount);
}

void TextureDebugPanel::renderTexturesTab()
{
    auto tracker = TextureTracker::getInstance();
    auto& textureInfo = tracker->getTextureInfo();
    
    CCLOG("=== Texture Details ===");
    
    std::vector<const TextureTrackInfo*> filtered;
    for (const auto& pair : textureInfo)
    {
        if (!filterMatch(pair.first))
            continue;
        
        if (_minMemoryFilter > 0.0f && pair.second.memorySize < static_cast<size_t>(_minMemoryFilter * 1024 * 1024))
            continue;
        
        filtered.push_back(&pair.second);
    }
    
    std::sort(filtered.begin(), filtered.end(),
        [this](const TextureTrackInfo* a, const TextureTrackInfo* b) {
            switch (_sortType)
            {
                case SortType::BY_NAME:
                    return _sortAscending ? a->filePath < b->filePath : a->filePath > b->filePath;
                case SortType::BY_MEMORY:
                    return _sortAscending ? a->memorySize < b->memorySize : a->memorySize > b->memorySize;
                case SortType::BY_AGE:
                    return _sortAscending ? a->getAgeInSeconds() < b->getAgeInSeconds() : a->getAgeInSeconds() > b->getAgeInSeconds();
                case SortType::BY_IDLE:
                    return _sortAscending ? a->getIdleTimeInSeconds() < b->getIdleTimeInSeconds() : a->getIdleTimeInSeconds() > b->getIdleTimeInSeconds();
                case SortType::BY_HITS:
                    return _sortAscending ? a->cacheHitCount < b->cacheHitCount : a->cacheHitCount > b->cacheHitCount;
                default:
                    return a->memorySize > b->memorySize;
            }
        });
    
    for (const auto* info : filtered)
    {
        bool isDuplicate = info->loadCount > 1 || info->instanceCount > 1;
        bool isLongIdle = info->getIdleTimeInSeconds() >= tracker->getLongIdleThreshold();
        
        std::string marker;
        if (_highlightDuplicates && isDuplicate)
            marker += "[DUP] ";
        if (_highlightLeaks && isLongIdle)
            marker += "[LEAK] ";
        
        CCLOG("%s%s | %s | %dx%d | %s | %s | Age:%.1fs | Idle:%.1fs | RC:%d | Hits:%d | Load:%d | Inst:%d | SF:%zu | Anim:%zu",
            marker.c_str(),
            info->filePath.c_str(),
            info->getSourceString().c_str(),
            info->width, info->height,
            info->getPixelFormatString().c_str(),
            info->getMemorySizeString().c_str(),
            info->getAgeInSeconds(),
            info->getIdleTimeInSeconds(),
            info->retainCount,
            info->cacheHitCount,
            info->loadCount,
            info->instanceCount,
            info->spriteFrames.size(),
            info->animations.size());
        
        if (isDuplicate)
        {
            CCLOG("  Duplicate Type: %s", info->getDuplicateTypeString().c_str());
        }
        
        for (const auto& sf : info->spriteFrames)
        {
            CCLOG("  -> SpriteFrame: %s", sf.c_str());
        }
        for (const auto& anim : info->animations)
        {
            CCLOG("  -> Animation: %s", anim.c_str());
        }
    }
}

void TextureDebugPanel::renderSpriteFramesTab()
{
    auto tracker = TextureTracker::getInstance();
    auto& spriteFrameInfo = tracker->getSpriteFrameInfo();
    
    CCLOG("=== SpriteFrame Details ===");
    
    for (const auto& pair : spriteFrameInfo)
    {
        if (!filterMatch(pair.first))
            continue;
        
        const auto& info = pair.second;
        bool isLongIdle = info.getIdleTimeInSeconds() >= tracker->getLongIdleThreshold();
        
        std::string marker;
        if (_highlightLeaks && isLongIdle)
            marker = "[LEAK] ";
        
        CCLOG("%s%s | Plist:%s | Tex:%s | Age:%.1fs | Idle:%.1fs | RC:%d | Anim:%zu",
            marker.c_str(),
            info.name.c_str(),
            info.plistFile.c_str(),
            info.texturePath.c_str(),
            info.getAgeInSeconds(),
            info.getIdleTimeInSeconds(),
            info.retainCount,
            info.animations.size());
        
        for (const auto& anim : info.animations)
        {
            CCLOG("  -> Animation: %s", anim.c_str());
        }
    }
}

void TextureDebugPanel::renderAnimationsTab()
{
    auto tracker = TextureTracker::getInstance();
    auto& animationInfo = tracker->getAnimationInfo();
    
    CCLOG("=== Animation Details ===");
    
    for (const auto& pair : animationInfo)
    {
        if (!filterMatch(pair.first))
            continue;
        
        const auto& info = pair.second;
        
        CCLOG("%s | Frames:%zu | Age:%.1fs | Idle:%.1fs | RC:%d",
            info.name.c_str(),
            info.spriteFrames.size(),
            info.getAgeInSeconds(),
            info.getIdleTimeInSeconds(),
            info.retainCount);
        
        for (const auto& sf : info.spriteFrames)
        {
            CCLOG("  -> SpriteFrame: %s", sf.c_str());
        }
    }
}

void TextureDebugPanel::renderDuplicatesTab()
{
    auto tracker = TextureTracker::getInstance();
    
    CCLOG("=== Duplicate Loaded Textures ===");
    
    auto samePathMulti = tracker->getSamePathMultiInstanceTextures();
    auto multiPathSame = tracker->getMultiPathSameResourceTextures();
    
    if (samePathMulti.empty() && multiPathSame.empty())
    {
        CCLOG("No duplicate loaded textures found.");
        return;
    }
    
    auto& textureInfo = tracker->getTextureInfo();
    
    if (!samePathMulti.empty())
    {
        CCLOG("\n--- Same Path, Multiple Instances (same file loaded multiple times) ---");
        for (const auto& path : samePathMulti)
        {
            auto it = textureInfo.find(path);
            if (it != textureInfo.end())
            {
                const auto& info = it->second;
                CCLOG("[DUP-SAME] %s | Instances: %d | Loaded: %d | Hits:%d | Memory:%s",
                    info.filePath.c_str(),
                    info.instanceCount,
                    info.loadCount,
                    info.cacheHitCount,
                    info.getMemorySizeString().c_str());
            }
        }
    }
    
    if (!multiPathSame.empty())
    {
        CCLOG("\n--- Multiple Paths, Same Resource (different paths, same content) ---");
        for (const auto& path : multiPathSame)
        {
            auto it = textureInfo.find(path);
            if (it != textureInfo.end())
            {
                const auto& info = it->second;
                CCLOG("[DUP-MULTI] %s | Loaded: %d | Hits:%d | Memory:%s | %dx%d %s",
                    info.filePath.c_str(),
                    info.loadCount,
                    info.cacheHitCount,
                    info.getMemorySizeString().c_str(),
                    info.width, info.height,
                    info.getPixelFormatString().c_str());
            }
        }
    }
}

void TextureDebugPanel::renderLeaksTab()
{
    auto tracker = TextureTracker::getInstance();
    float idleThreshold = tracker->getLongIdleThreshold();
    
    CCLOG("=== Long Idle Resources (>= %.0fs) ===", idleThreshold);
    
    auto& textureInfo = tracker->getTextureInfo();
    CCLOG("--- Long Idle Textures ---");
    for (const auto& pair : textureInfo)
    {
        if (pair.second.getIdleTimeInSeconds() >= idleThreshold)
        {
            const auto& info = pair.second;
            CCLOG("[LEAK] %s | Memory:%s | Idle:%.1fs | RC:%d | SF:%zu",
                info.filePath.c_str(),
                info.getMemorySizeString().c_str(),
                info.getIdleTimeInSeconds(),
                info.retainCount,
                info.spriteFrames.size());
        }
    }
    
    auto& spriteFrameInfo = tracker->getSpriteFrameInfo();
    CCLOG("--- Long Idle SpriteFrames ---");
    for (const auto& pair : spriteFrameInfo)
    {
        if (pair.second.getIdleTimeInSeconds() >= idleThreshold)
        {
            const auto& info = pair.second;
            CCLOG("[LEAK] %s | Plist:%s | Idle:%.1fs | RC:%d",
                info.name.c_str(),
                info.plistFile.c_str(),
                info.getIdleTimeInSeconds(),
                info.retainCount);
        }
    }
}

void TextureDebugPanel::renderSceneTexturesTab()
{
    auto tracker = TextureTracker::getInstance();
    
    CCLOG("=== Current Scene: Texture Details ===");
    
    auto& textureInfo = tracker->getTextureInfo();
    int sceneTexCount = 0;
    size_t sceneMemTotal = 0;
    
    for (const auto& pair : textureInfo)
    {
        const auto& info = pair.second;
        int sceneRefs = info.getCurrentSceneReferenceCount();
        if (sceneRefs <= 0)
            continue;
        
        if (!filterMatch(pair.first))
            continue;
        
        if (_minMemoryFilter > 0.0f && info.memorySize < static_cast<size_t>(_minMemoryFilter * 1024 * 1024))
            continue;
        
        sceneTexCount++;
        sceneMemTotal += info.memorySize;
        
        bool isDuplicate = info.loadCount > 1 || info.instanceCount > 1;
        bool isLongIdle = info.getIdleTimeInSeconds() >= tracker->getLongIdleThreshold();
        
        std::string marker;
        if (_highlightDuplicates && isDuplicate)
            marker += "[DUP] ";
        if (_highlightLeaks && isLongIdle)
            marker += "[LEAK] ";
        
        CCLOG("%s%s | %s | %dx%d | %s | %s | Age:%.1fs | Idle:%.1fs | RC:%d | Hits:%d | SceneRefs:%d",
            marker.c_str(),
            info.filePath.c_str(),
            info.getSourceString().c_str(),
            info.width, info.height,
            info.getPixelFormatString().c_str(),
            info.getMemorySizeString().c_str(),
            info.getAgeInSeconds(),
            info.getIdleTimeInSeconds(),
            info.retainCount,
            info.cacheHitCount,
            sceneRefs);
        
        if (isDuplicate)
        {
            CCLOG("  Duplicate Type: %s", info.getDuplicateTypeString().c_str());
        }
        
        auto nodePaths = info.getCurrentSceneNodePaths();
        for (size_t i = 0; i < std::min(nodePaths.size(), size_t(5)); i++)
        {
            CCLOG("  -> Node: %s", nodePaths[i].c_str());
        }
        if (nodePaths.size() > 5)
        {
            CCLOG("  -> ... and %zu more nodes", nodePaths.size() - 5);
        }
        
        CCLOG("  -> SpriteFrames (%zu):", info.spriteFrames.size());
        for (const auto& sf : info.spriteFrames)
        {
            CCLOG("    - %s", sf.c_str());
        }
    }
    
    CCLOG("--- Scene Summary: %d textures, %s total ---",
        sceneTexCount,
        utils::getSizeString(sceneMemTotal).c_str());
}

void TextureDebugPanel::renderSceneSpriteFramesTab()
{
    auto tracker = TextureTracker::getInstance();
    
    CCLOG("=== Current Scene: SpriteFrame Details ===");
    
    auto& spriteFrameInfo = tracker->getSpriteFrameInfo();
    int sceneSfCount = 0;
    
    for (const auto& pair : spriteFrameInfo)
    {
        const auto& info = pair.second;
        int sceneRefs = info.getCurrentSceneReferenceCount();
        if (sceneRefs <= 0)
            continue;
        
        if (!filterMatch(pair.first))
            continue;
        
        sceneSfCount++;
        
        bool isLongIdle = info.getIdleTimeInSeconds() >= tracker->getLongIdleThreshold();
        
        std::string marker;
        if (_highlightLeaks && isLongIdle)
            marker = "[LEAK] ";
        
        CCLOG("%s%s | Plist:%s | Tex:%s | Age:%.1fs | Idle:%.1fs | RC:%d | SceneRefs:%d",
            marker.c_str(),
            info.name.c_str(),
            info.plistFile.c_str(),
            info.texturePath.c_str(),
            info.getAgeInSeconds(),
            info.getIdleTimeInSeconds(),
            info.retainCount,
            sceneRefs);
        
        auto nodePaths = info.getCurrentSceneNodePaths();
        for (size_t i = 0; i < std::min(nodePaths.size(), size_t(5)); i++)
        {
            CCLOG("  -> Node: %s", nodePaths[i].c_str());
        }
        if (nodePaths.size() > 5)
        {
            CCLOG("  -> ... and %zu more nodes", nodePaths.size() - 5);
        }
        
        CCLOG("  -> Animations (%zu):", info.animations.size());
        for (const auto& anim : info.animations)
        {
            CCLOG("    - %s", anim.c_str());
        }
    }
    
    CCLOG("--- Scene Summary: %d SpriteFrames ---", sceneSfCount);
}

void TextureDebugPanel::renderSceneAnimationsTab()
{
    auto tracker = TextureTracker::getInstance();
    
    CCLOG("=== Current Scene: Animation Details ===");
    
    auto& animationInfo = tracker->getAnimationInfo();
    int sceneAnimCount = 0;
    
    for (const auto& pair : animationInfo)
    {
        const auto& info = pair.second;
        int playCount = info.getCurrentScenePlayCount();
        if (playCount <= 0)
            continue;
        
        if (!filterMatch(pair.first))
            continue;
        
        sceneAnimCount++;
        
        CCLOG("%s | Frames:%zu | Age:%.1fs | Idle:%.1fs | RC:%d | Playing:%d",
            info.name.c_str(),
            info.spriteFrames.size(),
            info.getAgeInSeconds(),
            info.getIdleTimeInSeconds(),
            info.retainCount,
            playCount);
        
        auto playerPaths = info.getCurrentScenePlayerPaths();
        for (size_t i = 0; i < std::min(playerPaths.size(), size_t(5)); i++)
        {
            CCLOG("  -> Playing on: %s", playerPaths[i].c_str());
        }
        if (playerPaths.size() > 5)
        {
            CCLOG("  -> ... and %zu more players", playerPaths.size() - 5);
        }
        
        CCLOG("  -> SpriteFrames (%zu):", info.spriteFrames.size());
        for (size_t i = 0; i < std::min(info.spriteFrames.size(), size_t(5)); i++)
        {
            CCLOG("    - %s", info.spriteFrames[i].c_str());
        }
        if (info.spriteFrames.size() > 5)
        {
            CCLOG("    - ... and %zu more", info.spriteFrames.size() - 5);
        }
    }
    
    CCLOG("--- Scene Summary: %d playing animations ---", sceneAnimCount);
}

void TextureDebugPanel::renderPanelBackground()
{
}

void TextureDebugPanel::renderTabBar()
{
}

void TextureDebugPanel::renderResourceEntry(const std::string& name, const std::string& info, bool isSelected, bool isHighlighted, float yOffset, float height)
{
}

void TextureDebugPanel::updateCachedLists()
{
}

void TextureDebugPanel::sortTextureList()
{
}

void TextureDebugPanel::sortSpriteFrameList()
{
}

bool TextureDebugPanel::filterMatch(const std::string& name) const
{
    if (_searchFilter.empty())
        return true;
    
    return name.find(_searchFilter) != std::string::npos;
}

NS_CC_END
