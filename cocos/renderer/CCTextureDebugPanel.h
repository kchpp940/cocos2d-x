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

#ifndef __CC_TEXTURE_DEBUG_PANEL_H__
#define __CC_TEXTURE_DEBUG_PANEL_H__

#include "base/CCRef.h"
#include "renderer/CCTextureTracker.h"
#include "platform/CCPlatformMacros.h"
#include "base/CCEventKeyboard.h"
#include <string>
#include <vector>

NS_CC_BEGIN

class EventListenerKeyboard;
class Event;

class CC_DLL TextureDebugPanel
{
public:
    static TextureDebugPanel* getInstance();
    static void destroyInstance();

    void setEnabled(bool enabled);
    bool isEnabled() const;

    void setVisible(bool visible);
    bool isVisible() const;

    void toggleVisibility();

    enum class TabType
    {
        OVERVIEW = 0,
        TEXTURES = 1,
        SPRITEFRAMES = 2,
        ANIMATIONS = 3,
        DUPLICATES = 4,
        LEAKS = 5,
        SCENE_TEXTURES = 6,
        SCENE_SPRITEFRAMES = 7,
        SCENE_ANIMATIONS = 8
    };

    void setCurrentTab(TabType tab);
    TabType getCurrentTab() const;

    struct PanelRect
    {
        int x;
        int y;
        int width;
        int height;
    };

    void setPanelRect(const PanelRect& rect);
    PanelRect getPanelRect() const;

    void render();

    void refresh();

    void setAutoRefresh(bool enabled);
    bool isAutoRefresh() const;

    void setRefreshInterval(float seconds);
    float getRefreshInterval() const;

    void highlightDuplicates(bool highlight);
    bool isHighlightDuplicates() const;

    void highlightLeaks(bool highlight);
    bool isHighlightLeaks() const;

    void markSelectedForRelease();
    void releaseMarkedResources();

    const std::vector<std::string>& getSelectedTextures() const;
    const std::vector<std::string>& getSelectedSpriteFrames() const;

    void selectTexture(const std::string& path);
    void deselectTexture(const std::string& path);
    void clearTextureSelection();

    void selectSpriteFrame(const std::string& name);
    void deselectSpriteFrame(const std::string& name);
    void clearSpriteFrameSelection();

    std::string getSelectedTextureInfo() const;
    std::string getSelectedSpriteFrameInfo() const;

    float getMinMemoryFilter() const;
    void setMinMemoryFilter(float minMB);

    std::string getSearchFilter() const;
    void setSearchFilter(const std::string& filter);

    enum class SortType
    {
        BY_NAME = 0,
        BY_MEMORY = 1,
        BY_AGE = 2,
        BY_IDLE = 3,
        BY_HITS = 4
    };

    void setSortType(SortType type);
    SortType getSortType() const;

    void setSortAscending(bool ascending);
    bool isSortAscending() const;

    void setFilterByScene(bool enable);
    bool isFilterByScene() const;

    void updateNodeSceneMembership();

    bool onKeyPressed(EventKeyboard::KeyCode keyCode, Event* event);

private:
    TextureDebugPanel();
    ~TextureDebugPanel();

    static TextureDebugPanel* s_instance;

    bool _enabled;
    bool _visible;
    bool _autoRefresh;
    bool _highlightDuplicates;
    bool _highlightLeaks;
    bool _filterByScene;
    float _refreshInterval;
    float _lastRefreshTime;
    TabType _currentTab;
    PanelRect _panelRect;
    SortType _sortType;
    bool _sortAscending;
    float _minMemoryFilter;
    std::string _searchFilter;

    std::vector<std::string> _selectedTextures;
    std::vector<std::string> _selectedSpriteFrames;

    std::vector<TextureTrackInfo> _cachedTextureList;
    std::vector<SpriteFrameTrackInfo> _cachedSpriteFrameList;
    std::vector<AnimationTrackInfo> _cachedAnimationList;
    std::vector<std::string> _cachedDuplicateList;
    std::vector<std::string> _cachedLeakList;
    bool _needsRefresh;

    EventListenerKeyboard* _keyboardListener;

    void renderOverviewTab();
    void renderTexturesTab();
    void renderSpriteFramesTab();
    void renderAnimationsTab();
    void renderDuplicatesTab();
    void renderLeaksTab();
    void renderSceneTexturesTab();
    void renderSceneSpriteFramesTab();
    void renderSceneAnimationsTab();

    void renderPanelBackground();
    void renderTabBar();
    void renderResourceEntry(const std::string& name, const std::string& info, bool isSelected, bool isHighlighted, float yOffset, float height);

    void updateCachedLists();
    void sortTextureList();
    void sortSpriteFrameList();

    bool filterMatch(const std::string& name) const;
};

NS_CC_END

#endif // __CC_TEXTURE_DEBUG_PANEL_H__
