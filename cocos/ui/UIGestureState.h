/****************************************************************************
Copyright (c) 2013-2016 Chukong Technologies Inc.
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

#ifndef __UIGESTURESTATE_H__
#define __UIGESTURESTATE_H__

#include "ui/GUIExport.h"
#include "math/CCGeometry.h"
#include <list>

NS_CC_BEGIN

class Camera;
class Touch;
class Event;

/**
 * @addtogroup ui
 * @{
 */

namespace ui {

    /**
     * Unified gesture state shared between a Widget and its ancestor containers
     * (ScrollView / ListView / PageView) during a touch interaction.
     *
     * GestureState owns the complete event stream for a single press-move-release
     * sequence.  Widget, ScrollView, ListView and PageView no longer keep
     * their own copies of press / scroll / select / click flags; they drive the
     * state through the transition helpers below and query the same
     * properties when they need to make a decision.
     *
     * The state machine covers five logical transitions that used to be
     * scattered across Widget/ScrollView/ListView/PageView:
     *
     *   beginTouch      -> phase=Began, click armed, owner reset
     *   moveTouch       -> phase=Moved
     *   transferOwner   -> click disarmed, new owner set
     *   finalizeRelease -> phase=Ended, press cleared, owner/click reset
     *   finalizeCancel  -> phase=Cancelled, press cleared, owner/click reset
     *
     * Item selection for ListView is also tracked here so PageView (which
     * inherits from ListView) and any future list-like container can share
     * the same bookkeeping.
     */
    class CC_GUI_DLL GestureState
    {
    public:
        /**
         * Phase of the gesture lifecycle.
         */
        enum class Phase
        {
            Idle,
            Began,
            Moved,
            Ended,
            Cancelled
        };

        GestureState()
        : _hitted(false)
        , _hittedByCamera(nullptr)
        , _intercepting(false)
        , _bePressed(false)
        , _scrolling(false)
        , _clickArmed(false)
        , _isTouchBegin(false)
        , _previousPageIndex(-1)
        , _selectedItemIndex(-1)
        , _owner(nullptr)
        , _touchMovePreviousTimestamp(0)
        , _touchTotalTimeThreshold(0.5f)
        , _phase(Phase::Idle)
        {}

        ~GestureState() = default;

        /**
         * Reset every field to its idle value.  Useful between gestures.
         */
        void reset()
        {
            _touchBeganPosition.setZero();
            _touchMovePosition.setZero();
            _touchEndPosition.setZero();
            _hitted = false;
            _hittedByCamera = nullptr;
            _intercepting = false;
            _bePressed = false;
            _scrolling = false;
            _clickArmed = false;
            _isTouchBegin = false;
            _previousPageIndex = -1;
            _selectedItemIndex = -1;
            _owner = nullptr;
            _touchMoveDisplacements.clear();
            _touchMoveTimeDeltas.clear();
            _touchMovePreviousTimestamp = 0;
            _phase = Phase::Idle;
        }

        /* ---- Position & hit-testing (read-only for containers) ---- */

        void setBeganPosition(const Vec2& pos) { _touchBeganPosition = pos; }
        const Vec2& getBeganPosition() const { return _touchBeganPosition; }

        void setMovePosition(const Vec2& pos) { _touchMovePosition = pos; }
        const Vec2& getMovePosition() const { return _touchMovePosition; }

        void setEndPosition(const Vec2& pos) { _touchEndPosition = pos; }
        const Vec2& getEndPosition() const { return _touchEndPosition; }

        void setHitted(bool hitted) { _hitted = hitted; }
        bool isHitted() const { return _hitted; }

        void setHittedCamera(const Camera* camera) { _hittedByCamera = camera; }
        const Camera* getHittedCamera() const { return _hittedByCamera; }

        /* ---- State transitions ---- */

        /**
         * Enter the Began phase after a successful hit test.
         * Arms the click so that a future release without owner transfer fires
         * the click callback.
         */
        void beginTouch()
        {
            _phase = Phase::Began;
            _clickArmed = true;
            _owner = nullptr;
        }

        /**
         * Mark the gesture as moved.
         */
        void moveTouch()
        {
            _phase = Phase::Moved;
        }

        /**
         * Called by a container (ScrollView/ListView/PageView) when it decides
         * to take over the gesture.  Disarms the click on the original sender
         * so that on release it will fire cancelUpEvent rather than
         * releaseUpEvent.  `newOwner` is the widget that is now driving the
         * gesture (typically the nearest ancestor ScrollView).
         */
        void transferOwner(void* newOwner)
        {
            _clickArmed = false;
            _owner = newOwner;
            _intercepting = (newOwner != nullptr);
        }

        /**
         * Release phase transition.  Clears the press/scroll flags, disarms
         * the click and resets the owner.  The caller is responsible for
         * invoking the appropriate user-visible callback (releaseUpEvent or
         * cancelUpEvent) based on isClickArmed().
         */
        void finalizeRelease()
        {
            _phase = Phase::Ended;
            _bePressed = false;
            _scrolling = false;
            _owner = nullptr;
            _clickArmed = false;
        }

        /**
         * Cancel phase transition.  Same cleanup as finalizeRelease plus the
         * phase is set to Cancelled so callers can distinguish a cancellation
         * from a normal release.
         */
        void finalizeCancel()
        {
            _phase = Phase::Cancelled;
            _bePressed = false;
            _scrolling = false;
            _owner = nullptr;
            _clickArmed = false;
        }

        /* ---- Click / owner queries ---- */

        bool isClickArmed() const { return _clickArmed; }
        void* getOwner() const { return _owner; }

        /* ---- Interception queries ---- */

        void setIntercepting(bool intercepting) { _intercepting = intercepting; }
        bool isIntercepting() const { return _intercepting; }

        /* ---- Press / scroll / page bookkeeping ---- */

        void setBePressed(bool pressed) { _bePressed = pressed; }
        bool isBePressed() const { return _bePressed; }

        void setScrolling(bool scrolling) { _scrolling = scrolling; }
        bool isScrolling() const { return _scrolling; }

        void setTouchBegin(bool begin) { _isTouchBegin = begin; }
        bool isTouchBegin() const { return _isTouchBegin; }

        void setPreviousPageIndex(ssize_t index) { _previousPageIndex = index; }
        ssize_t getPreviousPageIndex() const { return _previousPageIndex; }

        /**
         * Track the currently selected item index for ListView/PageView.
         * Returns the previous value so callers can detect changes.
         */
        ssize_t setSelectedItemIndex(ssize_t index)
        {
            ssize_t previous = _selectedItemIndex;
            _selectedItemIndex = index;
            return previous;
        }
        ssize_t getSelectedItemIndex() const { return _selectedItemIndex; }

        /* ---- Velocity tracking ---- */

        void clearVelocity()
        {
            _touchMoveDisplacements.clear();
            _touchMoveTimeDeltas.clear();
            _touchMovePreviousTimestamp = 0;
        }

        void setTouchTotalTimeThreshold(float value) { _touchTotalTimeThreshold = value; }
        float getTouchTotalTimeThreshold() const { return _touchTotalTimeThreshold; }

        void setTouchMovePreviousTimestamp(long long ts) { _touchMovePreviousTimestamp = ts; }
        long long getTouchMovePreviousTimestamp() const { return _touchMovePreviousTimestamp; }

        void recordTouchMove(const Vec2& displacement, float timeDelta)
        {
            _touchMoveDisplacements.push_back(displacement);
            _touchMoveTimeDeltas.push_back(timeDelta);
        }

        void pruneTouchMove(size_t keep)
        {
            while (_touchMoveDisplacements.size() > keep)
            {
                _touchMoveDisplacements.pop_front();
            }
            while (_touchMoveTimeDeltas.size() > keep)
            {
                _touchMoveTimeDeltas.pop_front();
            }
        }

        size_t getTouchMoveCount() const { return _touchMoveDisplacements.size(); }

        const std::list<Vec2>& getTouchMoveDisplacements() const { return _touchMoveDisplacements; }
        const std::list<float>& getTouchMoveTimeDeltas() const { return _touchMoveTimeDeltas; }

        std::list<Vec2>& getTouchMoveDisplacements() { return _touchMoveDisplacements; }
        std::list<float>& getTouchMoveTimeDeltas() { return _touchMoveTimeDeltas; }

        /**
         * Returns the current phase of the gesture.  Useful for debugging and
         * for widgets that need to inspect the stream without owning it.
         */
        Phase getPhase() const { return _phase; }

        /**
         * Explicit phase-transition helpers.  Widget/ScrollView/PageView
         * should prefer beginTouch / moveTouch / finalizeRelease /
         * finalizeCancel / transferOwner since they also manage the click
         * arming and the owner.  These are exposed for rare cases where a
         * widget needs to advance the phase without side-effects.
         */
        void markPhaseBegan()     { _phase = Phase::Began; }
        void markPhaseMoved()     { _phase = Phase::Moved; }
        void markPhaseEnded()     { _phase = Phase::Ended; }
        void markPhaseCancelled() { _phase = Phase::Cancelled; }

    private:
        Vec2 _touchBeganPosition;
        Vec2 _touchMovePosition;
        Vec2 _touchEndPosition;
        bool _hitted;
        const Camera* _hittedByCamera;

        bool _intercepting;
        bool _bePressed;
        bool _scrolling;
        bool _clickArmed;

        bool _isTouchBegin;
        ssize_t _previousPageIndex;
        ssize_t _selectedItemIndex;
        void* _owner;

        std::list<Vec2> _touchMoveDisplacements;
        std::list<float> _touchMoveTimeDeltas;
        long long _touchMovePreviousTimestamp;
        float _touchTotalTimeThreshold;

        Phase _phase;
    };

}

NS_CC_END

#endif
