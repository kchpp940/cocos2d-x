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

#include "renderer/CCTextureCache.h"

#include <errno.h>
#include <stack>
#include <cctype>
#include <list>

#include "renderer/CCTexture2D.h"
#include "base/ccMacros.h"
#include "base/ccUTF8.h"
#include "base/CCDirector.h"
#include "base/CCScheduler.h"
#include "platform/CCFileUtils.h"
#include "base/ccUtils.h"
#include "base/CCNinePatchImageParser.h"
#include "renderer/backend/Device.h"
//#include "renderer/backend/StringUtils.h"


using namespace std;

NS_CC_BEGIN

std::string TextureCache::s_etc1AlphaFileSuffix = "@alpha";

// implementation TextureCache

void TextureCache::setETC1AlphaFileSuffix(const std::string& suffix)
{
    s_etc1AlphaFileSuffix = suffix;
}

std::string TextureCache::getETC1AlphaFileSuffix()
{
    return s_etc1AlphaFileSuffix;
}

TextureCache::TextureCache()
: _loadingThread(nullptr)
, _needQuit(false)
, _asyncRefCount(0)
, _textureRecord(_textures)
{
    _textureRecord.setKeyResolver([](const std::string& key) {
        return FileUtils::getInstance()->fullPathForFilename(key);
    });
    _textureRecord.setCleanupHandler([this](Texture2D* texture) {
        if (texture)
        {
            std::string path = _textureRecord.getKeyForResource(texture);
            if (!path.empty())
            {
                TextureTracker::getInstance()->removeTextureByPath(path);
                ResourceDependencyRegistry::getInstance()->cascadeRemove(
                    ResourceDependencyRegistry::DependencyType::TEXTURE_TO_SPRITEFRAME,
                    path
                );
                ResourceDependencyRegistry::getInstance()->removeAllDependenciesForResource(
                    ResourceDependencyRegistry::DependencyType::TEXTURE_TO_SPRITEFRAME,
                    path
                );
            }
        }
    });
}

TextureCache::~TextureCache()
{
    CCLOGINFO("deallocing TextureCache: %p", this);

    for (auto& texture : _textures)
        texture.second->release();

    CC_SAFE_DELETE(_loadingThread);
}

std::string TextureCache::getDescription() const
{
    return StringUtils::format("<TextureCache | Number of textures = %d>", static_cast<int>(_textures.size()));
}

// AsyncStruct has been replaced by AsyncLoadTask and AsyncRequestHandle in CCResourceCache.h

/**
 The addImageAsync logic follow the steps:
 - find the image has been add or not, if not add an AsyncStruct to _requestQueue  (GL thread)
 - get AsyncStruct from _requestQueue, load res and fill image data to AsyncStruct.image, then add AsyncStruct to _responseQueue (Load thread)
 - on schedule callback, get AsyncStruct from _responseQueue, convert image to texture, then delete AsyncStruct (GL thread)

 the Critical Area include these members:
 - _requestQueue: locked by _requestMutex
 - _responseQueue: locked by _responseMutex

 the object's life time:
 - AsyncStruct: construct and destruct in GL thread
 - image data: new in Load thread, delete in GL thread(by Image instance)

 Note:
 - all AsyncStruct referenced in _asyncStructQueue, for unbind function use.

 How to deal add image many times?
 - At first, this situation is abnormal, we only ensure the logic is correct.
 - If the image has been loaded, the after load image call will return immediately.
 - If the image request is in queue already, there will be more than one request in queue,
 - In addImageAsyncCallback, will deduplicate the request to ensure only create one texture.

 Does process all response in addImageAsyncCallback consume more time?
 - Convert image to texture faster than load image from disk, so this isn't a
 problem.

 Call unbindImageAsync(path) to prevent the call to the callback when the
 texture is loaded.
 */
void TextureCache::addImageAsync(const std::string &path, const std::function<void(Texture2D*)>& callback)
{
    addImageAsync( path, callback, path );
}

/**
 The addImageAsync logic follow the steps:
 - find the image has been add or not, if not add an AsyncLoadTask to _requestQueue  (GL thread)
 - get AsyncLoadTask from _requestQueue, load res and fill image data to task.image, then add task to _responseQueue (Load thread)
 - on schedule callback, get task from _responseQueue, convert image to texture, then dispatch callbacks to all requests (GL thread)

 the Critical Area include these members:
 - _requestQueue: locked by _requestMutex
 - _responseQueue: locked by _responseMutex

 Key improvements:
 - Same path requests share one AsyncLoadTask, but each has its own AsyncRequestHandle
 - Each request can be cancelled independently without affecting others
 - Callbacks are dispatched per-request, not per-task
 */
void TextureCache::addImageAsync(const std::string &path, const std::function<void(Texture2D*)>& callback, const std::string& callbackKey)
{
    std::string fullpath = _textureRecord.resolveKey(path);

    Texture2D *texture = _textureRecord.find(fullpath);
    if (texture != nullptr)
    {
        TextureTracker::getInstance()->trackTextureCacheHit(fullpath, texture);
        if (callback) callback(texture);
        return;
    }

    // check if file exists
    if (fullpath.empty() || !FileUtils::getInstance()->isFileExist(fullpath)) {
        if (callback) callback(nullptr);
        return;
    }

    // lazy init
    if (_loadingThread == nullptr)
    {
        // create a new thread to load images
        _needQuit = false;
        _loadingThread = new (std::nothrow) std::thread(&TextureCache::loadImage, this);
    }

    if (0 == _asyncRefCount)
    {
        Director::getInstance()->getScheduler()->schedule(CC_SCHEDULE_SELECTOR(TextureCache::addImageAsyncCallBack), this, 0, false);
    }

    ++_asyncRefCount;

    // create request handle
    auto* request = new AsyncRequestHandle(fullpath, callback);
    request->setCallbackKey(callbackKey);

    // get or create load task
    auto* task = AsyncLoadManager::getInstance()->getOrCreateTask(fullpath);

    // if task is already loaded, callback immediately
    if (task->getStatus() == AsyncLoadTask::Status::LOADED)
    {
        request->invoke(task->getTexture());
        delete request;
        --_asyncRefCount;
        if (0 == _asyncRefCount)
        {
            Director::getInstance()->getScheduler()->unschedule(CC_SCHEDULE_SELECTOR(TextureCache::addImageAsyncCallBack), this);
        }
        return;
    }

    // add request to task
    task->addRequest(request);

    // if task is pending, add to request queue for loading
    if (task->getStatus() == AsyncLoadTask::Status::PENDING)
    {
        task->setStatus(AsyncLoadTask::Status::LOADING);
        std::unique_lock<std::mutex> ul(_requestMutex);
        _requestQueue.push_back(task);
        _sleepCondition.notify_one();
    }

    // track request for unbind
    _asyncStructQueue.push_back(request);
}

void TextureCache::unbindImageAsync(const std::string& callbackKey)
{
    if (_asyncStructQueue.empty())
    {
        return;
    }

    for (auto it = _asyncStructQueue.begin(); it != _asyncStructQueue.end(); )
    {
        auto* request = static_cast<AsyncRequestHandle*>(*it);
        if (request->getCallbackKey() == callbackKey)
        {
            request->cancel();
            it = _asyncStructQueue.erase(it);
        }
        else
        {
            ++it;
        }
    }
}

void TextureCache::unbindAllImageAsync()
{
    if (_asyncStructQueue.empty())
    {
        return;
    }

    for (auto* request : _asyncStructQueue)
    {
        static_cast<AsyncRequestHandle*>(request)->cancel();
    }
    _asyncStructQueue.clear();
}

void TextureCache::loadImage()
{
    AsyncLoadTask *task = nullptr;
    while (!_needQuit)
    {
        std::unique_lock<std::mutex> ul(_requestMutex);
        // pop an AsyncLoadTask from request queue
        if (_requestQueue.empty())
        {
            task = nullptr;
        }
        else
        {
            task = static_cast<AsyncLoadTask*>(_requestQueue.front());
            _requestQueue.pop_front();
        }

        if (nullptr == task) {
            if (_needQuit) {
                break;
            }
            _sleepCondition.wait(ul);
            continue;
        }
        ul.unlock();

        // load image
        Image* image = new (std::nothrow) Image();
        bool loadSuccess = image->initWithImageFileThreadSafe(task->getPath());

        // ETC1 ALPHA supports.
        Image* imageAlpha = nullptr;
        if (loadSuccess && image->getFileType() == Image::Format::ETC && !s_etc1AlphaFileSuffix.empty())
        { // check whether alpha texture exists & load it
            auto alphaFile = task->getPath() + s_etc1AlphaFileSuffix;
            if (FileUtils::getInstance()->isFileExist(alphaFile))
            {
                imageAlpha = new (std::nothrow) Image();
                imageAlpha->initWithImageFileThreadSafe(alphaFile);
            }
        }

        task->setImage(image);
        task->setImageAlpha(imageAlpha);
        task->setLoadSuccess(loadSuccess);

        // push the task to response queue
        _responseMutex.lock();
        _responseQueue.push_back(task);
        _responseMutex.unlock();
    }
}

void TextureCache::addImageAsyncCallBack(float /*dt*/)
{
    Texture2D *texture = nullptr;
    AsyncLoadTask *task = nullptr;
    while (true)
    {
        // pop an AsyncLoadTask from response queue
        _responseMutex.lock();
        if (_responseQueue.empty())
        {
            task = nullptr;
        }
        else
        {
            task = static_cast<AsyncLoadTask*>(_responseQueue.front());
            _responseQueue.pop_front();
        }
        _responseMutex.unlock();

        if (nullptr == task) {
            break;
        }

        // check the image has been convert to texture or not
        texture = _textureRecord.findExact(task->getPath());
        if (texture == nullptr)
        {
            // convert image to texture
            if (task->isLoadSuccess())
            {
                Image* image = task->getImage();
                // generate texture in render thread
                texture = new (std::nothrow) Texture2D();

                texture->initWithImage(image, Texture2D::getDefaultAlphaPixelFormat());
                //parse 9-patch info
                this->parseNinePatchImage(image, texture, task->getPath());
#if CC_ENABLE_CACHE_TEXTURE_DATA
                // cache the texture file name
                VolatileTextureMgr::addImageTexture(texture, task->getPath());
#endif
                // cache the texture. retain it, since it is added in the map
                _textures.emplace(task->getPath(), texture);
                texture->retain();

                TextureTracker::getInstance()->trackTextureLoad(task->getPath(), texture, ResourceSource::FILE);

                texture->autorelease();
                // ETC1 ALPHA supports.
                Image* imageAlpha = task->getImageAlpha();
                if (imageAlpha && imageAlpha->getFileType() == Image::Format::ETC) {
                    auto alphaTexture = new(std::nothrow) Texture2D();
                    if(alphaTexture != nullptr && alphaTexture->initWithImage(imageAlpha, Texture2D::getDefaultAlphaPixelFormat())) {
                        texture->setAlphaTexture(alphaTexture);
                    }
                    CC_SAFE_RELEASE(alphaTexture);
                }
            }
            else {
                texture = nullptr;
                CCLOG("cocos2d: failed to call TextureCache::addImageAsync(%s)", task->getPath().c_str());
            }
        }

        // update task status and dispatch callbacks
        task->setTexture(texture);
        task->setStatus(AsyncLoadTask::Status::LOADED);
        task->dispatchCallbacks(texture);

        // remove requests from _asyncStructQueue
        // Note: the actual request handles are managed by the task and cleaned up in dispatchCallbacks

        // clean up the task from AsyncLoadManager
        AsyncLoadManager::getInstance()->removeTask(task->getPath());

        --_asyncRefCount;
    }

    if (0 == _asyncRefCount)
    {
        Director::getInstance()->getScheduler()->unschedule(CC_SCHEDULE_SELECTOR(TextureCache::addImageAsyncCallBack), this);
    }
}

Texture2D * TextureCache::addImage(const std::string &path)
{
    Texture2D * texture = nullptr;
    Image* image = nullptr;
    // Split up directory and filename
    // MUTEX:
    // Needed since addImageAsync calls this method from a different thread

    std::string fullpath = _textureRecord.resolveKey(path);
    if (fullpath.size() == 0)
    {
        return nullptr;
    }

    texture = _textureRecord.find(fullpath);
    if (texture != nullptr)
    {
        TextureTracker::getInstance()->trackTextureCacheHit(fullpath, texture);
    }

    if (!texture)
    {
        // all images are handled by UIImage except PVR extension that is handled by our own handler
        do
        {
            image = new (std::nothrow) Image();
            CC_BREAK_IF(nullptr == image);

            bool bRet = image->initWithImageFile(fullpath);
            CC_BREAK_IF(!bRet);

            texture = new (std::nothrow) Texture2D();

            if (texture && texture->initWithImage(image))
            {
#if CC_ENABLE_CACHE_TEXTURE_DATA
                // cache the texture file name
                VolatileTextureMgr::addImageTexture(texture, fullpath);
#endif
                // texture already retained, no need to re-retain it
                _textures.emplace(fullpath, texture);
                TextureTracker::getInstance()->trackTextureLoad(fullpath, texture, ResourceSource::FILE);

                //-- ANDROID ETC1 ALPHA SUPPORTS.
                std::string alphaFullPath = path + s_etc1AlphaFileSuffix;
                if (image->getFileType() == Image::Format::ETC && !s_etc1AlphaFileSuffix.empty() && FileUtils::getInstance()->isFileExist(alphaFullPath))
                {
                    Image alphaImage;
                    if (alphaImage.initWithImageFile(alphaFullPath))
                    {
                        Texture2D *pAlphaTexture = new(std::nothrow) Texture2D;
                        if(pAlphaTexture != nullptr && pAlphaTexture->initWithImage(&alphaImage)) {
                            texture->setAlphaTexture(pAlphaTexture);
                        }
                        CC_SAFE_RELEASE(pAlphaTexture);
                    }
                }

                //parse 9-patch info
                this->parseNinePatchImage(image, texture, path);
            }
            else
            {
                CCLOG("cocos2d: Couldn't create texture for file:%s in TextureCache", path.c_str());
                CC_SAFE_RELEASE(texture);
                texture = nullptr;
            }
        } while (0);
    }

    CC_SAFE_RELEASE(image);

    return texture;
}

void TextureCache::parseNinePatchImage(cocos2d::Image *image, cocos2d::Texture2D *texture, const std::string& path)
{
    if (NinePatchImageParser::isNinePatchImage(path))
    {
        Rect frameRect = Rect(0, 0, image->getWidth(), image->getHeight());
        NinePatchImageParser parser(image, frameRect, false);
        texture->addSpriteFrameCapInset(nullptr, parser.parseCapInset());
    }

}

Texture2D* TextureCache::addImage(Image *image, const std::string &key)
{
    CCASSERT(image != nullptr, "TextureCache: image MUST not be nil");
    CCASSERT(image->getData() != nullptr, "TextureCache: image MUST not be nil");

    Texture2D * texture = _textureRecord.find(key);
    if (texture != nullptr)
    {
        TextureTracker::getInstance()->trackTextureCacheHit(key, texture);
    }
    else
    {
        texture = new (std::nothrow) Texture2D();

        if (texture)
        {
            if (texture->initWithImage(image))
            {
                _textures.emplace(key, texture);
                TextureTracker::getInstance()->trackTextureLoad(key, texture, ResourceSource::IMAGE);
            }
            else
            {
                CC_SAFE_RELEASE(texture);
                texture = nullptr;
                CCLOG("cocos2d: initWithImage failed!");
            }
        }
        else
        {
            CCLOG("cocos2d: Allocating memory for Texture2D failed!");
        }
    }

#if CC_ENABLE_CACHE_TEXTURE_DATA
    VolatileTextureMgr::addImage(texture, image);
#endif

    return texture;
}

bool TextureCache::reloadTexture(const std::string& fileName)
{
    Texture2D * texture = nullptr;
    Image * image = nullptr;

    std::string fullpath = _textureRecord.resolveKey(fileName);
    if (fullpath.size() == 0)
    {
        return false;
    }

    texture = _textureRecord.find(fullpath);

    bool ret = false;
    if (!texture) {
        texture = this->addImage(fullpath);
        ret = (texture != nullptr);
    }
    else
    {
        do {
            image = new (std::nothrow) Image();
            CC_BREAK_IF(nullptr == image);

            bool bRet = image->initWithImageFile(fullpath);
            CC_BREAK_IF(!bRet);

            ret = texture->initWithImage(image);
        } while (0);
    }

    CC_SAFE_RELEASE(image);

    return ret;
}

// TextureCache - Remove

void TextureCache::removeAllTextures()
{
    for (auto& texture : _textures) {
        _textureRecord.unregisterResource(texture.second);
    }
    _textures.clear();
}

void TextureCache::removeUnusedTextures()
{
    std::vector<std::string> keysToRemove;
    for (auto it = _textures.cbegin(); it != _textures.cend(); ++it) {
        if (it->second->getReferenceCount() == 1) {
            keysToRemove.push_back(it->first);
        }
    }

    for (const auto& key : keysToRemove) {
        CCLOG("cocos2d: TextureCache: removing unused texture: %s", key.c_str());
        _textureRecord.unregisterResource(key);
    }
}

void TextureCache::removeTexture(Texture2D* texture)
{
    if (!texture)
    {
        return;
    }

    _textureRecord.unregisterResource(texture);
}

void TextureCache::removeTextureForKey(const std::string &textureKeyName)
{
    std::string key = _textureRecord.resolveKey(textureKeyName);
    _textureRecord.unregisterResource(key);
}

Texture2D* TextureCache::getTextureForKey(const std::string &textureKeyName) const
{
    Texture2D* texture = _textureRecord.find(textureKeyName);
    if (texture != nullptr)
    {
        TextureTracker::getInstance()->trackTextureCacheHit(_textureRecord.resolveKey(textureKeyName), texture);
    }
    return texture;
}

std::string TextureCache::getTextureFilePath(cocos2d::Texture2D* texture) const
{
    return _textureRecord.getKeyForResource(texture);
}

void TextureCache::waitForQuit()
{
    // notify sub thread to quick
    std::unique_lock<std::mutex> ul(_requestMutex);
    _needQuit = true;
    _sleepCondition.notify_one();
    ul.unlock();
    if (_loadingThread) _loadingThread->join();
}

std::string TextureCache::getCachedTextureInfo() const
{
    std::string buffer;
    char buftmp[4096];

    unsigned int count = 0;
    unsigned int totalBytes = 0;

    for (auto& texture : _textures) {

        memset(buftmp, 0, sizeof(buftmp));


        Texture2D* tex = texture.second;
        unsigned int bpp = tex->getBitsPerPixelForFormat();
        // Each texture takes up width * height * bytesPerPixel bytes.
        auto bytes = tex->getPixelsWide() * tex->getPixelsHigh() * bpp / 8;
        totalBytes += bytes;
        count++;
        snprintf(buftmp, sizeof(buftmp) - 1, "\"%s\" rc=%lu id=%p %lu x %lu @ %ld bpp => %lu KB\n",
            texture.first.c_str(),
            (long)tex->getReferenceCount(),
            tex->getBackendTexture(),
            (long)tex->getPixelsWide(),
            (long)tex->getPixelsHigh(),
            (long)bpp,
            (long)bytes / 1024);

        buffer += buftmp;
    }

    snprintf(buftmp, sizeof(buftmp) - 1, "TextureCache dumpDebugInfo: %ld textures, for %lu KB (%.2f MB)\n", (long)count, (long)totalBytes / 1024, totalBytes / (1024.0f*1024.0f));
    buffer += buftmp;

    return buffer;
}

void TextureCache::renameTextureWithKey(const std::string& srcName, const std::string& dstName)
{
    Texture2D* tex = _textureRecord.find(srcName);

    if (tex != nullptr) {
        std::string fullpath = _textureRecord.resolveKey(dstName);

        Image* image = new (std::nothrow) Image();
        if (image)
        {
            bool ret = image->initWithImageFile(dstName);
            if (ret)
            {
                tex->initWithImage(image);
                std::string srcKey = _textureRecord.resolveKey(srcName);
                _textureRecord.unregisterResource(srcKey);
                _textures.emplace(fullpath, tex);
                tex->retain();
            }
            CC_SAFE_DELETE(image);
        }
    }
}

#if CC_ENABLE_CACHE_TEXTURE_DATA

std::list<VolatileTexture*> VolatileTextureMgr::_textures;
bool VolatileTextureMgr::_isReloading = false;

VolatileTexture::VolatileTexture(Texture2D *t)
: _texture(t)
, _uiImage(nullptr)
, _cashedImageType(kInvalid)
, _textureData(nullptr)
, _pixelFormat(backend::PixelFormat::RGBA8888)
, _fileName("")
, _text("")
{
}

VolatileTexture::~VolatileTexture()
{
    CC_SAFE_RELEASE(_uiImage);
}

void VolatileTextureMgr::addImageTexture(Texture2D *tt, const std::string& imageFileName)
{
    if (_isReloading)
    {
        return;
    }

    VolatileTexture *vt = findVolotileTexture(tt);

    vt->_cashedImageType = VolatileTexture::kImageFile;
    vt->_fileName = imageFileName;
    vt->_pixelFormat = tt->getPixelFormat();
}

void VolatileTextureMgr::addImage(Texture2D *tt, Image *image)
{
    if (tt == nullptr || image == nullptr)
        return;
    
    VolatileTexture *vt = findVolotileTexture(tt);
    image->retain();
    vt->_uiImage = image;
    vt->_cashedImageType = VolatileTexture::kImage;
    vt->_pixelFormat = tt->getPixelFormat();
}

VolatileTexture* VolatileTextureMgr::findVolotileTexture(Texture2D *tt)
{
    VolatileTexture *vt = nullptr;
    for (const auto& texture : _textures)
    {
        VolatileTexture *v = texture;
        if (v->_texture == tt)
        {
            vt = v;
            break;
        }
    }

    if (!vt)
    {
        vt = new (std::nothrow) VolatileTexture(tt);
        _textures.push_back(vt);
    }

    return vt;
}

void VolatileTextureMgr::addDataTexture(Texture2D *tt, void* data, int dataLen, backend::PixelFormat pixelFormat, const Size& contentSize)
{
    if (_isReloading)
    {
        return;
    }

    VolatileTexture *vt = findVolotileTexture(tt);

    vt->_cashedImageType = VolatileTexture::kImageData;
    vt->_textureData = data;
    vt->_dataLen = dataLen;
    vt->_pixelFormat = pixelFormat;
    vt->_textureSize = contentSize;
}

void VolatileTextureMgr::addStringTexture(Texture2D *tt, const char* text, const FontDefinition& fontDefinition)
{
    if (_isReloading)
    {
        return;
    }

    VolatileTexture *vt = findVolotileTexture(tt);

    vt->_cashedImageType = VolatileTexture::kString;
    vt->_text = text;
    vt->_fontDefinition = fontDefinition;
}

void VolatileTextureMgr::removeTexture(Texture2D *t)
{
    for (auto& item : _textures)
    {
        VolatileTexture *vt = item;
        if (vt->_texture == t)
        {
            _textures.remove(vt);
            delete vt;
            break;
        }
    }
}

void VolatileTextureMgr::reloadAllTextures()
{
    _isReloading = true;
    CCLOG("reload all texture");

    for (auto& texture : _textures)
    {
        VolatileTexture *vt = texture;

        switch (vt->_cashedImageType)
        {
        case VolatileTexture::kImageFile:
        {
            reloadTexture(vt->_texture, vt->_fileName, vt->_pixelFormat);

            // etc1 support check whether alpha texture exists & load it
            auto alphaFile = vt->_fileName + TextureCache::getETC1AlphaFileSuffix();
            reloadTexture(vt->_texture->getAlphaTexture(), alphaFile, vt->_pixelFormat);
        }
        break;
        case VolatileTexture::kImageData:
        {
            vt->_texture->initWithData(vt->_textureData,
                vt->_dataLen,
                vt->_pixelFormat,
                vt->_textureSize.width,
                vt->_textureSize.height,
                vt->_textureSize);
        }
        break;
        case VolatileTexture::kString:
        {
            vt->_texture->initWithString(vt->_text.c_str(), vt->_fontDefinition);
        }
        break;
        case VolatileTexture::kImage:
        {
            vt->_texture->initWithImage(vt->_uiImage, vt->_pixelFormat);
        }
        break;
        default:
            break;
        }
    }

    _isReloading = false;
}

void VolatileTextureMgr::reloadTexture(Texture2D* texture, const std::string& filename, backend::PixelFormat pixelFormat)
{
    if (!texture)
        return;

    Image* image = new (std::nothrow) Image();
    Data data = FileUtils::getInstance()->getDataFromFile(filename);

    if (image && image->initWithImageData(data.getBytes(), data.getSize()))
        texture->initWithImage(image, pixelFormat);

    CC_SAFE_RELEASE(image);
}

#endif // CC_ENABLE_CACHE_TEXTURE_DATA

NS_CC_END

