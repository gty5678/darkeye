#include "dvd_scene/CoverTextureCache.h"
#include "DvdSceneResources.h"
#include <QDateTime>
#include <QElapsedTimer>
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
    m_writer.setMaxThreadCount(1);
    m_writer.setThreadPriority(QThread::LowPriority);
    m_pool.setMaxThreadCount(std::max(1,QThread::idealThreadCount()));
    auto texture=std::make_shared<render3d::TextureData>();
    texture->stream=render3d::TextureData::Stream::Placeholder;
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
    m_writer.waitForDone();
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
    if(path.isEmpty()) return;
    const auto revision=QUuid::createUuid().toString();
    m_revisions.insert(path,revision);
    m_revisions.insert(QFileInfo(path).absoluteFilePath(),revision);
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
    const auto bytes=source.toLatin1()+"|auto-v2|"+QByteArray::number(int(kind))+"|"+QByteArray::number(pixels);
    return QString::fromLatin1(QCryptographicHash::hash(bytes,QCryptographicHash::Sha256).toHex());
}

static bool prepareReader(QImageReader &reader,int pixels,bool byHeight)
{
    const auto original=reader.size();
    if(!original.isValid() || original.width()>32768 || original.height()>32768) return false;
    // Match the upright sleeve height even if the reader rotates after scaling.
    const bool rotated=byHeight && reader.transformation().testFlag(QImageIOHandler::TransformationRotate90);
    const int extent=byHeight ? (rotated ? original.width() : original.height())
                              : std::max(original.width(),original.height());
    if(pixels>0 && extent>pixels)
        reader.setScaledSize(QSize(std::max(1,qRound(original.width()*double(pixels)/extent)),
                                   std::max(1,qRound(original.height()*double(pixels)/extent))));
    return true;
}

bool CoverTextureCache::prewarmSpines(const QString &path,const QString &alternate,bool last)
{
    if(m_directory.isEmpty() || m_diskBudget<=0) return true;
    // Never put a collection-sized backlog in front of foreground saves. Only
    // value snapshots cross threads, so a shelf replacement needs no join.
    return m_writer.tryStart([path,alternate,revision=m_revisions.value(path),
            altRevision=m_revisions.value(alternate),directory=m_directory,budget=m_diskBudget,last] {
        const bool useAlt=!alternate.isEmpty() && QFileInfo(alternate).isFile();
        const QFileInfo file(useAlt ? alternate : path);
        if(file.isFile()) {
            const auto rev=useAlt ? altRevision : revision;
            const auto version=versionKey(file,rev);
            QImage source;
            for(int height:{512,256}) {
                const auto key=textureKey(version,Kind::Spine,height);
                // Do not touch LRU timestamps just for scanning the shelf.
                if(QFileInfo::exists(SpineTexture::pathFor(directory,key))) continue;
                if(source.isNull()) {
                    QImageReader reader(file.filePath());
                    reader.setAutoTransform(true);
                    if(!prepareReader(reader,height,true)) break;
                    source=reader.read();
                    if(source.isNull()) break;
                }
                auto image=source.height()>height ? source.scaledToHeight(height,Qt::SmoothTransformation) : source;
                SpineTexture result{image,0,0,isFc2Cover(file.fileName())};
                result.pack();
                if(versionKey(QFileInfo(file.filePath()),rev)!=version) break;
                result.save(directory,key,budget);
            }
        }
        if(last) SpineTexture::trim(directory,budget);
    });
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
    if(auto texture=find(key)) { ++m_stats.memoryHits; return {key,std::move(texture),source}; }
    ++m_stats.placeholders;
    m_obsolete.remove(key);
    if(auto pending=m_queued.find(key);pending!=m_queued.end()) {
        pending->focused|=focused;
    } else if(!m_running.contains(key)) {
        m_queued.insert(key, {file.filePath(), pixels, ++m_requestOrder, focused, kind, revision});
        m_stats.maxQueue=std::max(m_stats.maxQueue,quint64(m_queued.size()));
        startDecodes();
    }
    return {key,m_placeholder,source};
}

void CoverTextureCache::recordSubmission(double milliseconds,int source)
{
    auto &samples=m_stats.latencyMs[source];
    if(samples.size()>=256) samples.removeFirst();
    samples.append(milliseconds);
}

bool CoverTextureCache::DecodeRequest::precedes(const DecodeRequest &b) const
{
    if(batch!=b.batch) return batch;
    if(!batch) {
        if(focused!=b.focused) return focused;
        if(pixels!=b.pixels) return pixels>b.pixels;
        return order<b.order;
    }
    return std::tuple(priority,speculative,!missing,distance,order)
         < std::tuple(b.priority,b.speculative,!b.missing,b.distance,b.order);
}

void CoverTextureCache::resetDescriptors()
{
    ++m_generation;
    m_alias.clear();
    m_versions.clear();
    QMutexLocker lock(&m_joinLock);
    m_resident.removeIf([](auto it){ return it.value().expired(); });
}

CoverTextureCache::Request CoverTextureCache::demand(const QString &path,const QString &alternate,
    int pixels,Kind kind,int priority,bool missing,double distance,bool speculative)
{
    if(path.isEmpty() && alternate.isEmpty()) return {{},m_placeholder};
    QByteArray bytes;
    QDataStream out(&bytes,QIODevice::WriteOnly);
    out<<path<<alternate<<m_revisions.value(path)<<m_revisions.value(alternate);
    const auto source=QString::fromLatin1(QCryptographicHash::hash(bytes,QCryptographicHash::Sha256).toHex());
    // Only a worker can confirm that this generation still names the same file.
    const auto key=textureKey(source+QString::number(m_generation),kind,pixels);
    if(m_traceDisk && !(speculative ? m_predicted : m_seen).contains(key)) {
        (speculative ? m_predicted : m_seen).insert(key);
        m_trace.append(QJsonObject{{"key",key},{"event",speculative?"prediction":"demand"},
            {"predicted",m_predicted.contains(key)},{"hit",m_live.value(physical(key)).lock()!=nullptr},
            {"pixels",pixels},{"priority",priority},{"missing",missing},
            {"ms",std::chrono::duration<double,std::milli>(std::chrono::steady_clock::now().time_since_epoch()).count()-m_traceBase}});
    }
    if(speculative) {
        m_protected.insert(physical(key));
        m_protected.insert(physical(textureKey(source+QString::number(m_generation),kind,256)));
    }
    if(auto texture=find(key)) {
        ++m_stats.memoryHits;
        auto it=m_entries.find(physical(key));
        if(!speculative && it!=m_entries.end() && it->speculative) {
            it->speculative=false;
            m_stats.prefetchHits+=texture!=m_placeholder;
            if(texture==m_placeholder)
                QMetaObject::invokeMethod(this,[this,key]{ emit promotedFailure(key); },Qt::QueuedConnection);
        }
        return {key,texture,source};
    }
    DecodeRequest r{path,pixels,++m_requestOrder,false,kind,m_revisions.value(path)};
    r.source=source+QString::number(m_generation);
    r.alternate=alternate;
    r.alternateRevision=m_revisions.value(alternate);
    r.batch=true;
    r.priority=priority;
    r.distance=distance;
    r.missing=missing;
    r.speculative=speculative;
    r.estimate=4ULL*pixels*(pixels/6+36);
    auto it=m_batch.find(key);
    if(it==m_batch.end() || r.precedes(*it)) m_batch.insert(key,r);
    return {key,m_placeholder,source};
}

std::shared_ptr<const render3d::TextureData> CoverTextureCache::preview(const QString &source,int pixels,QString *confirmed)
{
    for(int h:{pixels,256}) {
        const auto key=textureKey(source+QString::number(m_generation),Kind::Spine,h);
        auto texture=find(key);
        if(!texture || texture==m_placeholder) continue;
        auto it=m_entries.find(physical(key));
        if(it!=m_entries.end() && it->speculative) {
            it->speculative=false;
            ++m_stats.prefetchHits;
        }
        if(confirmed) *confirmed=version(key);
        ++m_stats.previews;
        return texture;
    }
    return {};
}

void CoverTextureCache::endBatch()
{
    QSet<QString> wanted;
    quint64 reserved=0;
    for(const auto &e:m_entries) if(e.speculative) reserved+=e.bytes;
    for(auto it=m_active.cbegin();it!=m_active.cend();++it) {
        const auto next=m_batch.constFind(it.key());
        if(next!=m_batch.cend() ? next->speculative : it->speculative) reserved+=it->estimate;
    }
    QList<QString> reclaim;
    for(auto it=m_entries.cbegin();it!=m_entries.cend();++it)
        if(it->speculative && !m_protected.contains(it.key())) reclaim.append(it.key());
    std::sort(reclaim.begin(),reclaim.end(),[&](const auto &a,const auto &b) {
        return m_entries.constFind(a)->lastUse>m_entries.constFind(b)->lastUse;
    });
    auto keys=m_batch.keys();
    std::sort(keys.begin(),keys.end(),[&](const auto &a,const auto &b) {
        return m_batch.constFind(a)->precedes(*m_batch.constFind(b));
    });
    for(auto key:keys) {
        auto r=m_batch.value(key);
        if(r.speculative && !limit()) continue;
        // Replace stale-direction entries only under pressure, oldest first.
        if(r.speculative && !m_running.contains(key)) {
            const auto need=r.estimate<=limit() ? r.estimate : 4ULL*256*(256/6+36);
            while(need<=limit() && reserved+need>limit() && !reclaim.isEmpty()) {
                const auto entry=m_entries.take(reclaim.takeLast());
                reserved-=entry.bytes;
                m_bytes-=entry.bytes;
                m_stats.wastedBytes+=entry.bytes;
            }
        }
        if(r.speculative && reserved+r.estimate>limit() && !m_running.contains(key)) {
            if(r.pixels<=256 || r.kind!=Kind::Spine) continue;
            r.pixels=256;
            r.estimate=4ULL*256*(256/6+36);
            key=textureKey(r.source,r.kind,r.pixels);
            if(m_batch.contains(key) || find(key)) continue;
        }
        if(m_running.contains(key)) {
            if(m_active.value(key).speculative && !r.speculative) ++m_stats.promoted;
            r.order=m_active.value(key).order;
            m_active.insert(key,r);
        } else {
            if(r.speculative) {
                if(reserved+r.estimate>limit()) continue;
                reserved+=r.estimate;
            }
            auto old=m_queued.constFind(key);
            if(old!=m_queued.cend()) {
                r.order=old->order;
                r.queued=old->queued;
                if(!r.missing && m_requestOrder-r.order>512) {
                    r.distance=0;
                    r.missing=true; // bounded age bonus within this priority only
                }
            } else {
                if(m_traceDisk) m_trace.append(QJsonObject{{"event","queue"},{"key",key},
                    {"speculative",r.speculative},{"depth",int(m_queued.size()+1)},
                    {"ms",std::chrono::duration<double,std::milli>(r.queued.time_since_epoch()).count()-m_traceBase}});
                ++m_stats.requests[int(r.kind)];
                m_stats.placeholders+=!r.speculative;
            }
            m_queued.insert(key,r);
        }
        wanted.insert(key);
    }
    retainRequests(wanted);
    m_batch.clear();
    m_stats.maxQueue=std::max(m_stats.maxQueue,quint64(m_queued.size()));
    startDecodes();
}

int CoverTextureCache::foregroundCount() const
{
    int n=0;
    for(const auto &r:m_queued) n+=!r.speculative;
    for(auto it=m_active.cbegin();it!=m_active.cend();++it)
        n+=!it->speculative && !m_obsolete.contains(it.key());
    return n;
}

void CoverTextureCache::retainRequests(const QSet<QString> &keys)
{
    const auto queuedBefore=m_queued.size();
    for (auto it = m_queued.begin(); it != m_queued.end();) {
        if (keys.contains(it.key())) ++it;
        else it = m_queued.erase(it);
    }
    m_stats.cancelled+=queuedBefore-m_queued.size();
    const auto obsolete=m_running-keys;
    const bool changed=queuedBefore!=m_queued.size() || obsolete!=m_obsolete;
    m_obsolete=obsolete;
    if(changed) emit pendingChanged();
    m_live.removeIf([](auto it) { return it.value().expired(); });
}

void CoverTextureCache::collectImages(QHash<qint64,quint64> &images) const
{
    for(const auto &entry:m_entries)
        if(entry.texture) images.insert(entry.texture->image.cacheKey(),entry.texture->image.sizeInBytes());
}

void CoverTextureCache::clear(bool dropLive)
{
    resetDescriptors();
    for(const auto &entry:m_entries)
        if(entry.speculative) m_stats.wastedBytes+=entry.bytes;
    m_batch.clear();
    m_queued.clear();
    m_obsolete = m_running;
    if(dropLive) m_live.clear();
    else m_live.removeIf([](auto it){ return it.value().expired(); });
    {
        QMutexLocker lock(&m_joinLock);
        m_resident.clear();
    }
    m_entries.clear();
    m_bytes = 0;
    emit pendingChanged();
}

void CoverTextureCache::startDecodes()
{
    // Count work until its result is consumed on the GUI thread, bounding
    // both active decodes and decoded images waiting for delivery.
    while (!m_queued.isEmpty() && m_running.size() < m_pool.maxThreadCount()) {
        const auto next=std::min_element(m_queued.cbegin(),m_queued.cend(),
            [](const DecodeRequest &a,const DecodeRequest &b) { return a.precedes(b); });
        if(next->speculative && m_pool.maxThreadCount()>1
           && m_running.size()>=m_pool.maxThreadCount()-1) break;
        const QString key = next.key();
        const DecodeRequest request = m_queued.take(key);
        m_running.insert(key);
        m_active.insert(key,request);
        m_stats.issued+=request.speculative;
        emit dispatched(request.path,int(request.kind),request.priority,m_batchId,request.order);
        decode(key, request);
    }
    if(m_diskDirty && m_running.isEmpty()) {
        m_diskDirty=false;
        ((m_asyncWrite || m_backgroundWrites) ? m_writer : m_pool).start([directory=m_directory,budget=m_diskBudget] { SpineTexture::trim(directory,budget); });
    }
}

void CoverTextureCache::decode(const QString &key, const DecodeRequest &request)
{
    const int pixels=request.pixels;
    const QPointer<CoverTextureCache> context(this);
    m_pool.start(QRunnable::create([context,request,key,pixels,kind=request.kind,hook=m_hook,
                                  background=m_backgroundWrites,asyncWrite=m_asyncWrite,directory=m_directory,budget=m_diskBudget] {
        render3d::TextureData::Timeline timeline;
        timeline.queued=std::chrono::duration<double,std::milli>(request.queued.time_since_epoch()).count();
        const double queueMs=std::chrono::duration<double,std::milli>(
            std::chrono::steady_clock::now()-request.queued).count();
        timeline.worker=timeline.queued+queueMs;
        double decodeMs=0,packMs=0,writeMs=0;
        QElapsedTimer worker;
        worker.start();
        const bool useAlt=!request.alternate.isEmpty() && QFileInfo(request.alternate).isFile();
        const auto path=useAlt ? request.alternate : request.path;
        const auto revision=useAlt ? request.alternateRevision : request.revision;
        const auto version=versionKey(QFileInfo(path),revision);
        const auto diskKey=request.batch ? textureKey(version,kind,pixels) : key;
        const auto resource=request.batch ? QStringLiteral("resolved/")+diskKey : key;
        std::shared_ptr<const render3d::TextureData> resident;
        if(request.batch) {
            QMutexLocker lock(&context->m_joinLock);
            auto &group=context->m_joined[resource];
            group.append({key,request.order});
            if(group.size()>1) return;
            resident=context->m_resident.value(resource).lock();
        }
        const bool byHeight=kind==Kind::Shelf || kind==Kind::Spine;
        SpineTexture result;
        result.forceSingle=isFc2Cover(QFileInfo(path).fileName());
        auto &image=result.image;
        QString error;
        bool decoded=false;
        const bool disk=kind==Kind::Spine && !directory.isEmpty() && budget>0;
        bool hit=false;
        try {
            if(!resident && hook) hook(path);
            hit=!resident && disk && result.load(directory,diskKey,pixels);
            timeline.disk=timeline.worker+worker.nsecsElapsed()/1e6;
            timeline.diskHit=hit;
            if(!resident && !hit) {
                QImageReader reader(path);
                reader.setAutoTransform(true);
                if(prepareReader(reader,pixels,byHeight)) {
                    decoded=true;
                    const auto start=worker.nsecsElapsed();
                    image=reader.read();
                    decodeMs=(worker.nsecsElapsed()-start)/1e6;
                    timeline.decode=timeline.worker+worker.nsecsElapsed()/1e6;
                }
                if (image.isNull()) error=QStringLiteral("Cannot decode cover %1: %2").arg(path,reader.errorString());
                else {
                    if(byHeight && image.height()>pixels)
                        image=image.scaledToHeight(pixels,Qt::SmoothTransformation);
                    else if(!byHeight && pixels>0 && std::max(image.width(),image.height())>pixels)
                        image=image.scaled(pixels,pixels,Qt::KeepAspectRatio,Qt::SmoothTransformation);
                    if(kind!=Kind::Spine) image=image.convertToFormat(QImage::Format_RGBA8888);
                    if(kind==Kind::Spine) {
                        const auto before=worker.nsecsElapsed();
                        result.pack();
                        packMs=(worker.nsecsElapsed()-before)/1e6;
                        if(disk && textureKey(versionKey(QFileInfo(path),revision),kind,pixels)==diskKey) {
                            // One in-flight write, no unbounded queue of detached images.
                            const auto start=worker.nsecsElapsed();
                            if(background && !asyncWrite) {
                                // Disk persistence is optional. Never stall the visible queue
                                // behind a saturated writer; a later miss can rebuild the file.
                                const int units=int((image.sizeInBytes()+65535)/65536);
                                if(context->m_writeSpace.tryAcquire(units)) {
                                    context->m_writer.start([context,result,directory,diskKey,budget,units] {
                                        result.save(directory,diskKey,budget);
                                        context->m_writeSpace.release(units);
                                    });
                                    writeMs=-1;
                                }
                            } else if(asyncWrite && context->m_writer.tryStart([context,result,directory,diskKey,budget,key] {
                                QElapsedTimer timer;
                                timer.start();
                                result.save(directory,diskKey,budget);
                                QMetaObject::invokeMethod(context,[context,key,ms=timer.nsecsElapsed()/1e6] {
                                    context->m_trace.append(QJsonObject{{"event","write"},{"key",key},{"writeMs",ms}});
                                },Qt::QueuedConnection);
                            })) writeMs=-1;
                            else {
                                result.save(directory,diskKey,budget);
                                writeMs=(worker.nsecsElapsed()-start)/1e6;
                            }
                        }
                    }
                }
            }
        } catch(...) {
            image={};
            error=QStringLiteral("Cover decoding failed: %1").arg(path);
        }
        if (!context) return;
        QMetaObject::invokeMethod(context,[context,timeline,kind,diskKey,queueMs,decodeMs,packMs,writeMs,workerMs=worker.nsecsElapsed()/1e6,batch=request.batch,resource,version,resident,token=request.order,image=std::move(image),error,path,key,hit,decoded,disk,width=result.width] {
            if (!context) return;
            if(disk && !hit && width>image.width()) context->m_diskDirty=true;
            auto &stats=context->m_stats;
            if(context->m_traceDisk && disk && !resident) context->m_keys.insert(diskKey);
            stats.workerMs+=workerMs;
            stats.queueMs+=queueMs;
            stats.decodeMs+=decodeMs;
            stats.diskMisses+=disk && decoded && !hit;
            stats.decodes+=decoded;
            stats.diskHits+=hit;
            stats.failures+=!resident && image.isNull();
            stats.lastSize=image.size();
            stats.outputBytes+=image.sizeInBytes();
            if(width>image.width()) {
                stats.packedBytes+=image.sizeInBytes();
                stats.equivalentBytes+=4LL*width*image.height();
            }
            QList<std::pair<QString,quint64>> group{{key,token}};
            // Publish the weak result before allowing another worker to claim
            // this version. Never hold the join lock while emitting signals.
            QMutexLocker join(batch ? &context->m_joinLock : nullptr);
            if(batch) group=context->m_joined.take(resource);
            QList<QString> deliver;
            bool wanted=false;
            for(const auto &[alias,order]:group) {
                if(context->m_traceDisk) {
                    const auto base=context->m_traceBase;
                    context->m_trace.append(QJsonObject{{"event","result"},{"key",alias},{"resource",resource},
                        {"queued",timeline.queued-base},{"worker",timeline.worker-base},{"disk",timeline.disk-base},
                        {"hit",hit},{"readMs",decodeMs},{"packMs",packMs},{"writeMs",writeMs},
                        {"posted",timeline.worker+workerMs-base},{"obsolete",context->m_obsolete.contains(alias)},
                        {"delivered",std::chrono::duration<double,std::milli>(std::chrono::steady_clock::now().time_since_epoch()).count()-base}});
                }
                if(context->m_active.value(alias).order!=order) continue;
                auto active=context->m_active.take(alias);
                context->m_running.remove(alias);
                if(context->m_obsolete.remove(alias)) { ++stats.late; continue; }
                wanted=true;
                if(batch) {
                    context->m_alias.insert(alias,resource);
                    context->m_versions.insert(alias,version);
                }
                if(!active.speculative) deliver.append(alias);
            }
            if(!wanted) {
                if(batch) join.unlock();
                stats.obsoleteBytes+=image.sizeInBytes();
                context->startDecodes();
                emit context->pendingChanged();
                return;
            }
            Entry entry;
            entry.speculative=deliver.isEmpty();
            stats.completed+=entry.speculative;
            entry.error=error;
            entry.lastUse=++context->m_clock;
            if(resident) {
                entry.texture=resident;
                entry.bytes=resident->image.sizeInBytes();
            } else if (image.isNull()) entry.texture=context->m_placeholder;
            else {
                auto texture=std::make_shared<render3d::TextureData>();
                texture->source=path;
                texture->streamKey=resource;
                texture->timeline=timeline;
                texture->timeline.ready=std::chrono::duration<double,std::milli>(
                    std::chrono::steady_clock::now().time_since_epoch()).count();
                texture->original=kind==Kind::Original;
                texture->streamVersion=version;
                if(width>image.width()) {
                    const SpineTexture layout{{},width,image.height(),isFc2Cover(QFileInfo(path).fileName())};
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
                texture->stream=texture->bandStart>0 ? render3d::TextureData::Stream::Spine
                                                     : render3d::TextureData::Stream::Cover;
                texture->image=image;
                context->m_live.insert(resource,texture);
                if(batch) context->m_resident.insert(resource,texture);
                entry.texture=std::move(texture);
                entry.bytes=quint64(image.sizeInBytes());
            }
            if(batch) join.unlock();
            auto existing=context->m_entries.find(resource);
            if(existing!=context->m_entries.end()) {
                context->m_bytes-=existing->bytes;
                entry.speculative&=existing->speculative;
            }
            context->m_bytes+=entry.bytes;
            context->m_entries.insert(resource,std::move(entry));
            // Receivers acquire a shared reference before cache eviction.
            for(const auto &alias:deliver) {
                if(!context) return;
                context->m_origin=resident ? 2 : hit ? 1 : 0;
                emit context->textureReady(alias);
                if(context) context->m_origin=2;
            }
            if(context) emit context->pendingChanged();
            if (context) {
                context->evict();
                context->startDecodes();
            }
        },Qt::QueuedConnection);
    }));
}

std::shared_ptr<const render3d::TextureData> CoverTextureCache::find(const QString &key)
{
    const auto it=m_entries.find(physical(key));
    if (it==m_entries.end()) return m_live.value(physical(key)).lock();
    it->lastUse=++m_clock;
    return it->texture;
}
QString CoverTextureCache::error(const QString &key) const
{
    const auto it=m_entries.constFind(physical(key));
    return it==m_entries.cend()?QString():it->error;
}
void CoverTextureCache::setBudget(quint64 bytes) { m_budget=bytes; evict(); }
void CoverTextureCache::evict()
{
    if(!limit()) {
        m_queued.removeIf([](auto it){ return it.value().speculative; });
        for(auto it=m_active.cbegin();it!=m_active.cend();++it)
            if(it->speculative) m_obsolete.insert(it.key());
    }
    quint64 speculative=0;
    for(const auto &e:m_entries) if(e.speculative) speculative+=e.bytes;
    while((speculative>limit() || m_bytes>m_budget || m_entries.size()>512) && !m_entries.isEmpty()) {
        auto oldest=m_entries.begin();
        for(auto it=m_entries.begin();it!=m_entries.end();++it)
            if(it->speculative!=oldest->speculative ? it->speculative : it->lastUse<oldest->lastUse) oldest=it;
        if(oldest->speculative) {
            speculative-=oldest->bytes;
            m_stats.wastedBytes+=oldest->bytes;
        }
        m_bytes-=oldest->bytes;
        m_entries.erase(oldest);
    }
}
} // namespace darkeye::dvd_scene
