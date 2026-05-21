/****************************************************************************
Copyright (c) 2008-2010 Ricardo Quesada
Copyright (c) 2010-2012 cocos2d-x.org
Copyright (c) 2011      Zynga Inc.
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

#ifndef __CCRESOURCE_CACHE_H__
#define __CCRESOURCE_CACHE_H__

#include <string>
#include <unordered_map>
#include <unordered_set>
#include <vector>
#include <functional>
#include <algorithm>

#include "base/CCRef.h"
#include "base/ccMacros.h"

NS_CC_BEGIN

/**
 * @addtogroup _2d
 * @{
 */

template <typename T, typename ContainerT>
class ResourceRecord
{
public:
    typedef std::function<std::string(const std::string&)> KeyResolver;
    typedef std::function<void(T*)> CleanupHandler;

    explicit ResourceRecord(ContainerT& container)
    : _container(container)
    {
    }

    void setKeyResolver(KeyResolver resolver)
    {
        _keyResolver = std::move(resolver);
    }

    void setCleanupHandler(CleanupHandler handler)
    {
        _cleanupHandler = std::move(handler);
    }

    std::string resolveKey(const std::string& key) const
    {
        if (_keyResolver)
        {
            return _keyResolver(key);
        }
        return key;
    }

    T* find(const std::string& key) const
    {
        auto it = _container.find(key);
        if (it != _container.end())
        {
            return it->second;
        }

        if (_keyResolver)
        {
            std::string resolvedKey = _keyResolver(key);
            if (resolvedKey != key)
            {
                auto resolvedIt = _container.find(resolvedKey);
                if (resolvedIt != _container.end())
                {
                    return resolvedIt->second;
                }
            }
        }

        return nullptr;
    }

    T* findExact(const std::string& key) const
    {
        auto it = _container.find(key);
        if (it != _container.end())
        {
            return it->second;
        }
        return nullptr;
    }

    void retainResource(T* resource)
    {
        CCASSERT(resource != nullptr, "ResourceRecord: resource must not be null");
        resource->retain();
    }

    void unregisterResource(const std::string& key)
    {
        auto it = _container.find(key);
        if (it != _container.end())
        {
            if (_cleanupHandler)
            {
                _cleanupHandler(it->second);
            }
            it->second->release();
            _container.erase(it);
        }
    }

    void unregisterResource(T* resource)
    {
        if (!resource) return;

        for (auto it = _container.begin(); it != _container.end(); ++it)
        {
            if (it->second == resource)
            {
                if (_cleanupHandler)
                {
                    _cleanupHandler(it->second);
                }
                it->second->release();
                _container.erase(it);
                break;
            }
        }
    }

    std::string getKeyForResource(T* resource) const
    {
        for (const auto& pair : _container)
        {
            if (pair.second == resource)
            {
                return pair.first;
            }
        }
        return "";
    }

private:
    ContainerT& _container;
    KeyResolver _keyResolver;
    CleanupHandler _cleanupHandler;
};

template <typename DepKey, typename ResKey>
class DependencyIndex
{
public:
    typedef std::function<void(const ResKey&)> ResourceRemover;

    void setResourceRemover(ResourceRemover remover)
    {
        _resourceRemover = std::move(remover);
    }

    void addDependency(const ResKey& resourceKey, const DepKey& dependencyKey)
    {
        _dependencyMap[dependencyKey].insert(resourceKey);
        _resourceToDependency[resourceKey] = dependencyKey;
    }

    void removeDependency(const ResKey& resourceKey)
    {
        auto depIt = _resourceToDependency.find(resourceKey);
        if (depIt != _resourceToDependency.end())
        {
            const DepKey& depKey = depIt->second;
            auto depMapIt = _dependencyMap.find(depKey);
            if (depMapIt != _dependencyMap.end())
            {
                depMapIt->second.erase(resourceKey);
                if (depMapIt->second.empty())
                {
                    _dependencyMap.erase(depMapIt);
                }
            }
            _resourceToDependency.erase(depIt);
        }
    }

    void removeByDependency(const DepKey& dependencyKey)
    {
        auto depIt = _dependencyMap.find(dependencyKey);
        if (depIt == _dependencyMap.end())
        {
            return;
        }

        std::vector<ResKey> keysToRemove(depIt->second.begin(), depIt->second.end());
        for (const auto& key : keysToRemove)
        {
            if (_resourceRemover)
            {
                _resourceRemover(key);
            }
            _resourceToDependency.erase(key);
        }

        _dependencyMap.erase(depIt);
    }

    void removeDependencyIndexOnly(const DepKey& dependencyKey)
    {
        auto depIt = _dependencyMap.find(dependencyKey);
        if (depIt == _dependencyMap.end())
        {
            return;
        }

        for (const auto& resourceKey : depIt->second)
        {
            _resourceToDependency.erase(resourceKey);
        }
        _dependencyMap.erase(depIt);
    }

    bool hasDependency(const DepKey& dependencyKey) const
    {
        auto it = _dependencyMap.find(dependencyKey);
        return it != _dependencyMap.end() && !it->second.empty();
    }

    DepKey getDependencyForKey(const ResKey& resourceKey) const
    {
        auto it = _resourceToDependency.find(resourceKey);
        if (it != _resourceToDependency.end())
        {
            return it->second;
        }
        return DepKey();
    }

    std::vector<ResKey> getKeysForDependency(const DepKey& dependencyKey) const
    {
        auto it = _dependencyMap.find(dependencyKey);
        if (it != _dependencyMap.end())
        {
            return std::vector<ResKey>(it->second.begin(), it->second.end());
        }
        return {};
    }

    void markGroupFull(const DepKey& dependencyKey, bool full)
    {
        _groupFullStatus[dependencyKey] = full;
    }

    bool isGroupFull(const DepKey& dependencyKey) const
    {
        auto it = _groupFullStatus.find(dependencyKey);
        return it != _groupFullStatus.end() && it->second;
    }

    void clearAll()
    {
        _dependencyMap.clear();
        _resourceToDependency.clear();
        _groupFullStatus.clear();
    }

    const std::unordered_map<DepKey, std::unordered_set<ResKey>>& getDependencyMap() const
    {
        return _dependencyMap;
    }

private:
    std::unordered_map<DepKey, std::unordered_set<ResKey>> _dependencyMap;
    std::unordered_map<ResKey, DepKey> _resourceToDependency;
    std::unordered_map<DepKey, bool> _groupFullStatus;
    ResourceRemover _resourceRemover;
};

class ResourceDependencyRegistry
{
public:
    typedef std::function<void(const std::string&)> DependencyChangeHandler;

    static ResourceDependencyRegistry* getInstance()
    {
        static ResourceDependencyRegistry instance;
        return &instance;
    }

    enum class DependencyType
    {
        TEXTURE_TO_SPRITEFRAME,
        SPRITEFRAME_TO_ANIMATION,
    };

    void addDependency(DependencyType type, const std::string& resourceKey, const std::string& dependentKey)
    {
        auto& forwardMap = _forwardDeps[type];
        auto& reverseMap = _reverseDeps[type];

        forwardMap[resourceKey].insert(dependentKey);
        reverseMap[dependentKey].insert(resourceKey);
    }

    void removeDependency(DependencyType type, const std::string& resourceKey, const std::string& dependentKey)
    {
        auto& forwardMap = _forwardDeps[type];
        auto& reverseMap = _reverseDeps[type];

        auto forwardIt = forwardMap.find(resourceKey);
        if (forwardIt != forwardMap.end())
        {
            forwardIt->second.erase(dependentKey);
            if (forwardIt->second.empty())
            {
                forwardMap.erase(forwardIt);
            }
        }

        auto reverseIt = reverseMap.find(dependentKey);
        if (reverseIt != reverseMap.end())
        {
            reverseIt->second.erase(resourceKey);
            if (reverseIt->second.empty())
            {
                reverseMap.erase(reverseIt);
            }
        }
    }

    void removeAllDependenciesForResource(DependencyType type, const std::string& resourceKey)
    {
        auto& forwardMap = _forwardDeps[type];
        auto& reverseMap = _reverseDeps[type];

        auto forwardIt = forwardMap.find(resourceKey);
        if (forwardIt != forwardMap.end())
        {
            for (const auto& dependentKey : forwardIt->second)
            {
                auto reverseIt = reverseMap.find(dependentKey);
                if (reverseIt != reverseMap.end())
                {
                    reverseIt->second.erase(resourceKey);
                    if (reverseIt->second.empty())
                    {
                        reverseMap.erase(reverseIt);
                    }
                }
            }
            forwardMap.erase(forwardIt);
        }
    }

    std::vector<std::string> getDependents(DependencyType type, const std::string& resourceKey) const
    {
        auto mapIt = _forwardDeps.find(type);
        if (mapIt == _forwardDeps.end())
        {
            return {};
        }

        auto it = mapIt->second.find(resourceKey);
        if (it == mapIt->second.end())
        {
            return {};
        }

        return std::vector<std::string>(it->second.begin(), it->second.end());
    }

    std::vector<std::string> getDependencies(DependencyType type, const std::string& dependentKey) const
    {
        auto mapIt = _reverseDeps.find(type);
        if (mapIt == _reverseDeps.end())
        {
            return {};
        }

        auto it = mapIt->second.find(dependentKey);
        if (it == mapIt->second.end())
        {
            return {};
        }

        return std::vector<std::string>(it->second.begin(), it->second.end());
    }

    void setCascadeRemover(DependencyType type, DependencyChangeHandler handler)
    {
        _cascadeRemovers[type] = std::move(handler);
    }

    void cascadeRemove(DependencyType type, const std::string& resourceKey)
    {
        auto handlerIt = _cascadeRemovers.find(type);
        if (handlerIt == _cascadeRemovers.end())
        {
            return;
        }

        auto& handler = handlerIt->second;
        if (!handler)
        {
            return;
        }

        auto mapIt = _forwardDeps.find(type);
        if (mapIt == _forwardDeps.end())
        {
            return;
        }

        auto it = mapIt->second.find(resourceKey);
        if (it == mapIt->second.end())
        {
            return;
        }

        std::vector<std::string> dependents(it->second.begin(), it->second.end());
        for (const auto& dependentKey : dependents)
        {
            handler(dependentKey);
        }
    }

    void clearAll()
    {
        _forwardDeps.clear();
        _reverseDeps.clear();
        _cascadeRemovers.clear();
    }

private:
    ResourceDependencyRegistry() = default;
    ~ResourceDependencyRegistry() = default;

    typedef std::unordered_map<std::string, std::unordered_set<std::string>> DependencyMap;
    typedef std::unordered_map<DependencyType, DependencyMap> TypedDependencyMap;

    TypedDependencyMap _forwardDeps;
    TypedDependencyMap _reverseDeps;
    std::unordered_map<DependencyType, DependencyChangeHandler> _cascadeRemovers;
};

class AsyncRequestHandle
{
public:
    typedef uint64_t RequestId;
    typedef std::function<void(Texture2D*)> LoadCallback;

    AsyncRequestHandle(const std::string& path, LoadCallback callback)
        : _id(_nextId++)
        , _path(path)
        , _callback(std::move(callback))
        , _cancelled(false)
        , _completed(false)
    {
    }

    RequestId getId() const { return _id; }
    const std::string& getPath() const { return _path; }
    const std::string& getCallbackKey() const { return _callbackKey; }
    bool isCancelled() const { return _cancelled; }
    bool isCompleted() const { return _completed; }

    void setCallbackKey(const std::string& key) { _callbackKey = key; }
    void cancel() { _cancelled = true; }

    void invoke(Texture2D* texture)
    {
        if (!_cancelled && _callback)
        {
            _callback(texture);
        }
        _completed = true;
    }

private:
    static RequestId _nextId;

    RequestId _id;
    std::string _path;
    std::string _callbackKey;
    LoadCallback _callback;
    std::atomic<bool> _cancelled;
    std::atomic<bool> _completed;
};

class AsyncLoadTask
{
public:
    enum class Status
    {
        PENDING,
        LOADING,
        LOADED,
        CANCELLED
    };

    AsyncLoadTask(const std::string& path)
        : _path(path)
        , _texture(nullptr)
        , _status(Status::PENDING)
        , _image(nullptr)
        , _imageAlpha(nullptr)
        , _loadSuccess(false)
    {
    }

    ~AsyncLoadTask()
    {
        CC_SAFE_DELETE(_image);
        CC_SAFE_DELETE(_imageAlpha);
    }

    const std::string& getPath() const { return _path; }
    Texture2D* getTexture() const { return _texture; }
    Status getStatus() const { return _status; }
    Image* getImage() const { return _image; }
    Image* getImageAlpha() const { return _imageAlpha; }
    bool isLoadSuccess() const { return _loadSuccess; }

    void setTexture(Texture2D* texture) { _texture = texture; }
    void setStatus(Status status) { _status = status; }
    void setImage(Image* image) { _image = image; }
    void setImageAlpha(Image* imageAlpha) { _imageAlpha = imageAlpha; }
    void setLoadSuccess(bool success) { _loadSuccess = success; }

    void addRequest(AsyncRequestHandle* request)
    {
        std::lock_guard<std::mutex> lock(_requestMutex);
        _requests.push_back(request);
    }

    void removeRequest(AsyncRequestHandle* request)
    {
        std::lock_guard<std::mutex> lock(_requestMutex);
        auto it = std::find(_requests.begin(), _requests.end(), request);
        if (it != _requests.end())
        {
            _requests.erase(it);
        }
    }

    size_t getRequestCount() const
    {
        std::lock_guard<std::mutex> lock(_requestMutex);
        return _requests.size();
    }

    void dispatchCallbacks(Texture2D* texture)
    {
        std::lock_guard<std::mutex> lock(_requestMutex);
        for (auto* request : _requests)
        {
            request->invoke(texture);
            delete request;
        }
        _requests.clear();
    }

    void cancelAllRequests()
    {
        std::lock_guard<std::mutex> lock(_requestMutex);
        for (auto* request : _requests)
        {
            request->cancel();
            delete request;
        }
        _requests.clear();
    }

private:
    std::string _path;
    Texture2D* _texture;
    std::atomic<Status> _status;
    Image* _image;
    Image* _imageAlpha;
    bool _loadSuccess;

    mutable std::mutex _requestMutex;
    std::vector<AsyncRequestHandle*> _requests;
};

class AsyncLoadManager
{
public:
    static AsyncLoadManager* getInstance()
    {
        static AsyncLoadManager instance;
        return &instance;
    }

    AsyncRequestHandle* createRequest(const std::string& path, AsyncRequestHandle::LoadCallback callback)
    {
        auto* request = new AsyncRequestHandle(path, std::move(callback));

        std::lock_guard<std::mutex> lock(_taskMutex);
        auto* task = getOrCreateTask(path);
        task->addRequest(request);

        _requestToTask[request->getId()] = task;

        return request;
    }

    void cancelRequest(AsyncRequestHandle* request)
    {
        if (!request) return;

        request->cancel();

        std::lock_guard<std::mutex> lock(_taskMutex);
        auto it = _requestToTask.find(request->getId());
        if (it != _requestToTask.end())
        {
            auto* task = it->second;
            task->removeRequest(request);
            _requestToTask.erase(it);
        }
    }

    AsyncLoadTask* getTask(const std::string& path)
    {
        std::lock_guard<std::mutex> lock(_taskMutex);
        auto it = _tasks.find(path);
        if (it != _tasks.end())
        {
            return it->second;
        }
        return nullptr;
    }

    AsyncLoadTask* getOrCreateTask(const std::string& path)
    {
        auto it = _tasks.find(path);
        if (it != _tasks.end())
        {
            return it->second;
        }

        auto* task = new AsyncLoadTask(path);
        _tasks[path] = task;
        return task;
    }

    void removeTask(const std::string& path)
    {
        std::lock_guard<std::mutex> lock(_taskMutex);
        auto it = _tasks.find(path);
        if (it != _tasks.end())
        {
            it->second->cancelAllRequests();
            delete it->second;
            _tasks.erase(it);
        }
    }

    void clearAll()
    {
        std::lock_guard<std::mutex> lock(_taskMutex);
        for (auto& pair : _tasks)
        {
            pair.second->cancelAllRequests();
            delete pair.second;
        }
        _tasks.clear();
        _requestToTask.clear();
    }

private:
    AsyncLoadManager() = default;
    ~AsyncLoadManager()
    {
        clearAll();
    }

    std::mutex _taskMutex;
    std::unordered_map<std::string, AsyncLoadTask*> _tasks;
    std::unordered_map<uint64_t, AsyncLoadTask*> _requestToTask;
};

NS_CC_END

#endif // __CCRESOURCE_CACHE_H__
