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

#include "base/CCNodeLifecycle.h"

#include "2d/CCNode.h"
#include "base/CCScheduler.h"
#include "2d/CCActionManager.h"
#include "base/CCEventDispatcher.h"

NS_CC_BEGIN

// --------------------------------------------------------------------------
// Tree-level lifecycle entry points
//
// These invoke the virtual hooks on the root node.  The hooks themselves
// recurse into the regular children list; subclasses that manage
// additional children (ProtectedNode, ClippingNode, Layout,
// TransitionScene, …) are responsible for overriding the hooks to also
// walk their own managed children.
//
// This design keeps NodeLifecycle free of knowledge about any Node
// subclass, while ensuring that every transition path goes through the
// same single entry point.
// --------------------------------------------------------------------------

void NodeLifecycle::enterTree(Node* root)
{
    if (root == nullptr)
        return;

    // Node::onEnter recursively emits onEnter for root + regular children.
    root->onEnter();
    // Node::onEnterTransitionDidFinish recursively emits the hook for
    // root + regular children.
    root->onEnterTransitionDidFinish();
}

void NodeLifecycle::exitTree(Node* root)
{
    if (root == nullptr)
        return;

    root->onExitTransitionDidStart();
    root->onExit();
}

void NodeLifecycle::exitAndCleanupTree(Node* root,
                                       bool doCleanup,
                                       ListenerCleanupPolicy policy)
{
    if (root == nullptr)
        return;

    exitTree(root);
    if (doCleanup)
    {
        cleanupTree(root, policy);
    }
}

void NodeLifecycle::cleanupTree(Node* root, ListenerCleanupPolicy policy)
{
    if (root == nullptr)
        return;

    // Delegate to Node::cleanupWithPolicy, which:
    //   1. Performs the standard virtual cleanup() (recursing into
    //      regular children, stopping actions and unscheduling
    //      timers).
    //   2. When policy == REMOVE_LISTENERS, additionally walks the
    //      subtree and removes event listeners from every node.
    //
    // Subclasses that manage additional children (ProtectedNode,
    // TransitionScene, MenuItemToggle, …) override cleanup() to also
    // walk their own managed children; the listener-removal walk in
    // Node::cleanupWithPolicy(REMOVE_LISTENERS) reaches every child
    // through the standard _children list.
    root->cleanupWithPolicy(policy);
}

// --------------------------------------------------------------------------
// Subsystem coordination helpers
//
// Every Node::pause / resume / cleanup call is redirected through these
// helpers so that the Scheduler, ActionManager and EventDispatcher are
// always manipulated as a consistent group.
// --------------------------------------------------------------------------

void NodeLifecycle::pauseSubsystems(Node* target)
{
    if (target == nullptr)
        return;

    target->getScheduler()->pauseTarget(target);
    target->getActionManager()->pauseTarget(target);
    target->getEventDispatcher()->pauseEventListenersForTarget(target);
}

void NodeLifecycle::resumeSubsystems(Node* target)
{
    if (target == nullptr)
        return;

    target->getScheduler()->resumeTarget(target);
    target->getActionManager()->resumeTarget(target);
    target->getEventDispatcher()->resumeEventListenersForTarget(target);
}

void NodeLifecycle::cleanupSubsystems(Node* target, ListenerCleanupPolicy policy)
{
    if (target == nullptr)
        return;

    // Stop all running actions registered on this target.
    target->stopAllActions();
    // Unschedule every timer and update callback registered on this target.
    target->unscheduleAllCallbacks();
    // Event listeners are only removed when the caller opts in.  The
    // default (KEEP_LISTENERS) preserves pre-v3.16 behaviour and matches
    // the historical note in Node::cleanup (see issue #18104).
    if (policy == ListenerCleanupPolicy::REMOVE_LISTENERS)
    {
        target->getEventDispatcher()->removeEventListenersForTarget(target);
    }
}

NS_CC_END
