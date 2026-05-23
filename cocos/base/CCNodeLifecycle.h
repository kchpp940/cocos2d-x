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
#pragma once

#include "platform/CCPlatformMacros.h"
#include "base/CCListenerCleanupPolicy.h"

NS_CC_BEGIN

class Node;

/**
 * @brief Unified lifecycle executor for Node trees.
 *
 * NodeLifecycle is the single source of truth for how enter / exit / cleanup
 * flows are applied to a node and its descendants.  It coordinates the
 * Scheduler, ActionManager and EventDispatcher consistently so that every
 * transition path — scene push/pop/replace, child attach/detach, transition
 * scenes, and director reset — goes through the same state machine.
 *
 * The tree-level helpers (enterTree, exitTree, exitAndCleanupTree) invoke
 * the virtual Node hooks (onEnter, onExit, cleanup, …) on the root, which
 * in turn recurse into the regular children.  Subclasses that manage
 * additional children (ProtectedNode, ClippingNode, Layout,
 * TransitionScene, …) are responsible for overriding those hooks to also
 * walk their own managed children; the recursion is therefore driven by
 * the virtual dispatch, not by NodeLifecycle itself.
 *
 * The subsystem helpers (pauseSubsystems, resumeSubsystems,
 * cleanupSubsystems) operate on a single target and are called by the
 * individual Node methods so that the Scheduler, ActionManager and
 * EventDispatcher are always manipulated as a consistent group.
 */
class CC_DLL NodeLifecycle
{
public:
    // ------------------------------------------------------------------
    // Tree-level lifecycle entry points
    //
    // These delegate to the virtual hooks on the root node; recursion
    // into children is handled by the hooks themselves.
    // ------------------------------------------------------------------

    /** Full enter lifecycle: onEnter (tree) → onEnterTransitionDidFinish (tree).
     *  Call this when a node (or scene) is becoming the active, running node.
     */
    static void enterTree(Node* root);

    /** Full exit lifecycle: onExitTransitionDidStart (tree) → onExit (tree).
     *  Call this when a node (or scene) is no longer the active, running node.
     */
    static void exitTree(Node* root);

    /** Exit + optional cleanup combined.  Used when detaching a child,
     *  popping a scene, or replacing a scene.
     *
     *  @param root        Root node to exit.
     *  @param doCleanup   If true, `cleanup()` is invoked after exit.
     *  @param policy      Controls whether event listeners are also removed.
     *                     Default is KEEP_LISTENERS for backward
     *                     compatibility; pass REMOVE_LISTENERS when the
     *                     subtree is being permanently discarded
     *                     (e.g. Director::reset, popScene with full
     *                     teardown).
     */
    static void exitAndCleanupTree(Node* root,
                                   bool doCleanup,
                                   ListenerCleanupPolicy policy = ListenerCleanupPolicy::KEEP_LISTENERS);

    /** Cleanup lifecycle only: stop actions, unschedule timers, recurse
     *  into children (via Node::cleanup virtual dispatch).  Event
     *  listener removal is controlled by `policy`.
     */
    static void cleanupTree(Node* root,
                            ListenerCleanupPolicy policy = ListenerCleanupPolicy::KEEP_LISTENERS);

    // ------------------------------------------------------------------
    // Subsystem coordination helpers
    //
    // These operate on a single target; they are called by Node methods
    // so that the Scheduler, ActionManager and EventDispatcher are
    // always manipulated consistently.
    // ------------------------------------------------------------------

    /** Pause all subsystems for the given target: scheduler timers,
     *  action manager, and event dispatcher listeners.
     */
    static void pauseSubsystems(Node* target);

    /** Resume all subsystems for the given target: scheduler timers,
     *  action manager, and event dispatcher listeners.
     */
    static void resumeSubsystems(Node* target);

    /** Stop all running actions, unschedule all timers / callbacks, and
     *  optionally remove event listeners on the target.
     *
     *  @param target   The node whose subsystems should be cleaned up.
     *  @param policy   Whether to remove event listeners.  Default is
     *                  KEEP_LISTENERS for backward compatibility.
     */
    static void cleanupSubsystems(Node* target,
                                  ListenerCleanupPolicy policy = ListenerCleanupPolicy::KEEP_LISTENERS);
};

NS_CC_END
