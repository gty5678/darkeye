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
#include "SpineTexture.h"
#include <QCryptographicHash>
#include <QDataStream>
#include <QUuid>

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
    return requestImage(path,alternatePath,0,focused,Kind::Original);
}

CoverTextureCache::Request CoverTextureCache::request(const QString &path,int pixels,
    const QString &alternatePath)
{
    return requestImage(path,alternatePath,std::clamp(pixels,64,4096),false,Kind::Thumbnail);
}

CoverTextureCache::Request CoverTextureCache::requestShelf(const QString &path,int height,
    const QString &alternatePath)
{
    return requestImage(path,alternatePath,std::max(1,height),false,Kind::Shelf);
}

CoverTextureCache::Request CoverTextureCache::requestSpine(const QString &path,int height,const QString &alternate)
{
    return requestImage(path,alternate,std::max(1,height),false,Kind::Spine);
}

void CoverTextureCache::setDiskCache(QString directory,qint64 budget)
{
    m_directory=std::move(directory);
    m_diskBudget=budget;
}

void CoverTextureCache::invalidate(const QString &path)
{
    if(!path.isEmpty()) m_revisions.insert(QFileInfo(path).absoluteFilePath(),QUuid::createUuid().toString());
}

static QString versionKey(const QFileInfo &file,const QString &revision)
{
    QByteArray bytes;
    QDataStream out(&bytes,QIODevice::WriteOnly);
    out.setVersion(QDataStream::Qt_6_0);
    out<<file.absoluteFilePath()<<file.lastModified().toMSecsSinceEpoch()<<file.size()<<revision;
    return QString::fromLatin1(QCryptographicHash::hash(bytes,QCryptographicHash::Sha256).toHex());
}

static QString textureKey(const QString &source,CoverTextureCache::Kind kind,int pixels)
{
    const auto bytes=source.toLatin1()+"|auto-v1|"+QByteArray::number(int(kind))+"|"+QByteArray::number(pixels);
    return QString::fromLatin1(QCryptographicHash::hash(bytes,QCryptographicHash::Sha256).toHex());
}

CoverTextureCache::Request CoverTextureCache::requestImage(const QString &path,
    const QString &alternatePath,int pixels,bool focused,Kind kind)
{
    const QFileInfo alternate(alternatePath);
    const QFileInfo file(!alternatePath.isEmpty() && alternate.isFile() ? alternate : QFileInfo(path));
    ++m_stats.requests[int(kind)];
    if(file.filePath().isEmpty()) { ++m_stats.placeholders; return {{},m_placeholder}; }
    const auto revision=m_revisions.value(file.absoluteFilePath());
    const auto source=versionKey(file,revision);
    const auto key=textureKey(source,kind,pixels);
    if(auto texture=find(key)) return {key,std::move(texture),source};
    ++m_stats.placeholders;
    m_obsolete.remove(key);
    if(auto pending=m_queued.find(key);pending!=m_queued.end()) {
        pending->focused|=focused;
    } else if(!m_running.contains(key)) {
        m_queued.insert(key, {file.filePath(), pixels, ++m_requestOrder, focused, kind, revision});
        startDecodes();
    }
    return {key,m_placeholder,source};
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
    if(m_diskDirty && m_running.isEmpty()) {
        m_diskDirty=false;
        m_pool.start([directory=m_directory,budget=m_diskBudget] { SpineTexture::trim(directory,budget); });
    }
}

void CoverTextureCache::decode(const QString &key, const DecodeRequest &request)
{
    const QString path = request.path;
    const int pixels=request.pixels;
    const QPointer<CoverTextureCache> context(this);
    m_pool.start(QRunnable::create([context,path,key,pixels,kind=request.kind,revision=request.revision,
                                  directory=m_directory,budget=m_diskBudget] {
        const bool byHeight=kind==Kind::Shelf || kind==Kind::Spine;
        SpineTexture result;
        auto &image=result.image;
        QString error;
        bool decoded=false;
        const bool disk=kind==Kind::Spine && !directory.isEmpty() && budget>0;
        const bool hit=disk && result.load(directory,key,pixels);
        if(!hit) {
            QImageReader reader(path);
            reader.setAutoTransform(true);
            const auto original=reader.size();

            if (original.isValid() && original.width()<=32768 && original.height()<=32768) {
                // The sleeve spans both panels. Match its upright height, even
                // when the image reader applies a quarter turn after scaling.
                const bool rotated=byHeight && reader.transformation().testFlag(QImageIOHandler::TransformationRotate90);
                const int extent=byHeight ? (rotated ? original.width() : original.height())
                                          : std::max(original.width(),original.height());
                if(pixels>0 && extent>pixels)
                    reader.setScaledSize(QSize(std::max(1,qRound(original.width()*double(pixels)/extent)),
                                               std::max(1,qRound(original.height()*double(pixels)/extent))));
                decoded=true;
                image=reader.read();
            }
            if (image.isNull()) error=QStringLiteral("Cannot decode cover %1: %2").arg(path,reader.errorString());
            else {
                if(byHeight && image.height()>pixels)
                    image=image.scaledToHeight(pixels,Qt::SmoothTransformation);
                else if(!byHeight && pixels>0 && std::max(image.width(),image.height())>pixels)
                    image=image.scaled(pixels,pixels,Qt::KeepAspectRatio,Qt::SmoothTransformation);
                image=image.convertToFormat(QImage::Format_RGBA8888);
                if(kind==Kind::Spine) {
                    result.pack();
                    if(disk && textureKey(versionKey(QFileInfo(path),revision),kind,pixels)==key)
                        result.save(directory,key,budget);
                }
            }
        }
        if (!context) return;
        QMetaObject::invokeMethod(context,[context,image=std::move(image),error,path,key,hit,decoded,disk,width=result.width] {
            if (!context) return;
            if(disk && !hit && width>image.width()) context->m_diskDirty=true;
            auto &stats=context->m_stats;
            stats.decodes+=decoded;
            stats.diskHits+=hit;
            stats.failures+=image.isNull();
            stats.lastSize=image.size();
            stats.outputBytes+=image.sizeInBytes();
            if(width>image.width()) {
                stats.packedBytes+=image.sizeInBytes();
                stats.equivalentBytes+=4LL*width*image.height();
            }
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
                if(width>image.width()) {
                    const SpineTexture layout{{},width};
                    texture->bandStart=float(layout.left())/width;
                    texture->bandEnd=float(layout.right())/width;
                    texture->wrapU=render3d::TextureData::Wrap::ClampToEdge;
                }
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
