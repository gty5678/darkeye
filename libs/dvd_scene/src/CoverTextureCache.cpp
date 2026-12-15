#include "dvd_scene/CoverTextureCache.h"
#include "DvdSceneResources.h"
#include <QDateTime>
#include <QFileInfo>
#include <QImageReader>
#include <QMetaObject>
#include <QPointer>
#include <QRunnable>
#include <QThread>
#include <algorithm>

namespace darkeye::dvd_scene {
CoverTextureCache::CoverTextureCache(QObject *parent):QObject(parent)
{
    initializeSceneResources();
    m_pool.setMaxThreadCount(std::max(1,QThread::idealThreadCount()));
    auto texture=std::make_shared<render3d::TextureData>();
    texture->source=QStringLiteral("DVD placeholder");
    texture->mipmap=render3d::TextureData::Mipmap::Linear;
    texture->maxAnisotropy=8;
    // Reuse the QML artwork for loading, absent and undecodable covers.
    texture->image=QImage(QStringLiteral(":/dvd_scene/maps/0.png")).convertToFormat(QImage::Format_RGBA8888);
    m_placeholder=std::move(texture);
}
CoverTextureCache::~CoverTextureCache()
{
    // Discard obsolete queued decodes before joining the bounded workers.
    // Keep this QObject alive until running tasks have posted their callbacks;
    // QObject destruction then removes those queued callbacks safely.
    m_pool.clear();
    m_pool.waitForDone();
}

CoverTextureCache::Request CoverTextureCache::requestOriginal(const QString &path,
    const QString &alternatePath,bool focused)
{
    return requestImage(path,alternatePath,0,focused);
}

CoverTextureCache::Request CoverTextureCache::request(const QString &path,int pixels,
    const QString &alternatePath)
{
    return requestImage(path,alternatePath,std::clamp(pixels,64,4096),false);
}

CoverTextureCache::Request CoverTextureCache::requestShelf(const QString &path,int height,
    const QString &alternatePath)
{
    return requestImage(path,alternatePath,std::max(1,height),false,true);
}

CoverTextureCache::Request CoverTextureCache::requestImage(const QString &path,
    const QString &alternatePath,int pixels,bool focused,bool byHeight)
{
    const QFileInfo alternate(alternatePath);
    const QFileInfo file(!alternatePath.isEmpty() && alternate.isFile() ? alternate : QFileInfo(path));
    if (file.filePath().isEmpty()) return {{},m_placeholder};
    QString key=QStringLiteral("%1|%2|%3|%4").arg(file.absoluteFilePath())
        .arg(file.lastModified().toMSecsSinceEpoch()).arg(file.size()).arg(pixels);
    if(byHeight) key+=QStringLiteral("|height");
    if (auto texture=find(key)) return {key,std::move(texture)};
    m_obsolete.remove(key);
    if(auto pending=m_queued.find(key);pending!=m_queued.end()) {
        pending->focused|=focused;
    } else if(!m_running.contains(key)) {
        m_queued.insert(key, {file.filePath(), pixels, ++m_requestOrder, focused, byHeight});
        startDecodes();
    }
    return {key,m_placeholder};
}

void CoverTextureCache::retainRequests(const QSet<QString> &keys)
{
    for (auto it = m_queued.begin(); it != m_queued.end();) {
        if (keys.contains(it.key())) ++it;
        else it = m_queued.erase(it);
    }
    m_obsolete = m_running - keys;
    m_live.removeIf([](auto it) { return it.value().expired(); });
}

void CoverTextureCache::clear()
{
    m_queued.clear();
    m_obsolete = m_running;
    m_live.removeIf([](auto it) { return it.value().expired(); });
    m_entries.clear();
    m_bytes = 0;
}

void CoverTextureCache::startDecodes()
{
    // Count work until its result is consumed on the GUI thread, bounding
    // both active decodes and decoded images waiting for delivery.
    while (!m_queued.isEmpty() && m_running.size() < m_pool.maxThreadCount()) {
        const auto next = std::max_element(m_queued.cbegin(), m_queued.cend(),
            [](const DecodeRequest &a, const DecodeRequest &b) {
                if(a.focused!=b.focused) return !a.focused;
                if(a.pixels!=b.pixels) return a.pixels<b.pixels;
                return a.order > b.order;
            });
        const QString key = next.key();
        const DecodeRequest request = m_queued.take(key);
        m_running.insert(key);
        decode(key, request);
    }
}

void CoverTextureCache::decode(const QString &key, const DecodeRequest &request)
{
    const QString path = request.path;
    const int pixels=request.pixels;
    const QPointer<CoverTextureCache> context(this);
    m_pool.start(QRunnable::create([context,path,key,pixels,byHeight=request.byHeight] {
        QImageReader reader(path);
        reader.setAutoTransform(true);
        const auto original=reader.size();
        QString error;
        QImage image;
        if (original.isValid() && original.width()<=32768 && original.height()<=32768) {
            // The sleeve spans both panels. Match its upright height, even
            // when the image reader applies a quarter turn after scaling.
            const bool rotated=byHeight && reader.transformation().testFlag(QImageIOHandler::TransformationRotate90);
            const int extent=byHeight ? (rotated ? original.width() : original.height())
                                      : std::max(original.width(),original.height());
            if(pixels>0 && extent>pixels)
                reader.setScaledSize(QSize(std::max(1,qRound(original.width()*double(pixels)/extent)),
                                           std::max(1,qRound(original.height()*double(pixels)/extent))));
            image=reader.read();
        }
        if (image.isNull()) error=QStringLiteral("Cannot decode cover %1: %2").arg(path,reader.errorString());
        else {
            if(byHeight && image.height()>pixels)
                image=image.scaledToHeight(pixels,Qt::SmoothTransformation);
            else if(!byHeight && pixels>0 && std::max(image.width(),image.height())>pixels)
                image=image.scaled(pixels,pixels,Qt::KeepAspectRatio,Qt::SmoothTransformation);
            image=image.convertToFormat(QImage::Format_RGBA8888);
        }
        if (!context) return;
        QMetaObject::invokeMethod(context,[context,image=std::move(image),error,path,key] {
            if (!context) return;
            context->m_running.remove(key);
            if (context->m_obsolete.remove(key)) {
                context->startDecodes();
                return;
            }
            Entry entry;
            entry.error=error;
            entry.lastUse=++context->m_clock;
            if (image.isNull()) entry.texture=context->m_placeholder;
            else {
                auto texture=std::make_shared<render3d::TextureData>();
                texture->source=path;
                texture->mipmap=render3d::TextureData::Mipmap::Linear;
                texture->maxAnisotropy=8;
                // request() already aligns textures to the screen's physical
                // pixels. Keep them out of the renderer's adaptive texture
                // budget so they are not downscaled again on the GPU.
                texture->preserveSourceResolution=true;
                texture->image=image;
                context->m_live.insert(key,texture);
                entry.texture=std::move(texture);
                entry.bytes=quint64(image.sizeInBytes());
            }
            context->m_bytes+=entry.bytes;
            context->m_entries.insert(key,std::move(entry));
            // Receivers acquire a shared reference before cache eviction.
            emit context->textureReady(key);
            if (context) {
                context->evict();
                context->startDecodes();
            }
        },Qt::QueuedConnection);
    }));
}

std::shared_ptr<const render3d::TextureData> CoverTextureCache::find(const QString &key)
{
    const auto it=m_entries.find(key);
    if (it==m_entries.end()) return m_live.value(key).lock();
    it->lastUse=++m_clock;
    return it->texture;
}
QString CoverTextureCache::error(const QString &key) const
{
    const auto it=m_entries.constFind(key);
    return it==m_entries.cend()?QString():it->error;
}
void CoverTextureCache::setBudget(quint64 bytes) { m_budget=bytes; evict(); }
void CoverTextureCache::evict()
{
    while((m_bytes>m_budget || m_entries.size()>512) && !m_entries.isEmpty()) {
        auto oldest=m_entries.begin();
        for(auto it=m_entries.begin();it!=m_entries.end();++it)
            if(it->lastUse<oldest->lastUse) oldest=it;
        m_bytes-=oldest->bytes;
        m_entries.erase(oldest);
    }
}
} // namespace darkeye::dvd_scene
