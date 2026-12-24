#pragma once
#include "render3d/Material.h"
#include <QObject>
#include <QJsonArray>
#include <QJsonObject>
#include <QThreadPool>
#include <QMap>
#include <QSet>
#include <functional>
#include <chrono>
#include <QMutex>
#include <QSemaphore>

namespace darkeye::dvd_scene {
class CoverTextureCache final: public QObject {
    Q_OBJECT
public:
    enum class Kind { Thumbnail, Original, Shelf, Spine };
    struct Statistics {
        quint64 requests[4]{}, decodes=0, diskHits=0, failures=0, placeholders=0, outputBytes=0;
        double workerMs=0,queueMs=0,decodeMs=0;
        quint64 cancelled=0,late=0,memoryHits=0,diskMisses=0;
        quint64 packedBytes=0, equivalentBytes=0;
        QSize lastSize;
        quint64 obsoleteBytes=0,prefetchHits=0,wastedBytes=0,maxQueue=0;
        QList<double> latencyMs[3];
        quint64 dragEvents=0,plans=0,candidates=0,overlap=0,issued=0,promoted=0,previews=0,completed=0;
        int placeholdersOnScreen=0;
    };
    void candidate(bool nearField) { ++m_stats.candidates; m_stats.overlap+=nearField; }
    void noteDrag() { ++m_stats.dragEvents; }
    void notePlan() { ++m_stats.plans; }
    Statistics statistics() const { return m_stats; }
    void traceDiskKeys(double base=0) {
        m_traceDisk=true;
        m_traceBase=base;
        m_asyncWrite=qgetenv("DARKEYE_STREAM_EXPERIMENT")=="async";
    }
    QJsonArray decodeTrace() const { return m_trace; }
    QStringList diskKeys() const { return m_keys.values(); }
    void setDiskCache(QString directory,qint64 budget=256LL*1024*1024);
    void invalidate(const QString &path);
    struct Request { QString key; std::shared_ptr<const render3d::TextureData> texture; QString sourceVersion; bool preview=false; };
    explicit CoverTextureCache(QObject *parent=nullptr);
    ~CoverTextureCache() override;
    Request requestOriginal(const QString &path,const QString &alternatePath={},bool focused=false);
    Request request(const QString &path,int pixels=256,const QString &alternatePath={});
    Request requestShelf(const QString &path,int height,const QString &alternatePath={});
    Request requestSpine(const QString &path,int height,const QString &alternatePath={});
    void beginBatch() { ++m_batchId; m_batch.clear(); m_protected.clear(); }
    Request demand(const QString &path,const QString &alternate,int pixels,Kind kind,
                   int priority,bool missing,double distance,bool speculative=false);
    void endBatch();
    void resetDescriptors();
    QString version(const QString &key) const { return m_versions.value(key); }
    int foregroundCount() const;
    void setPrefetchBudget(quint64 bytes) { m_limit=bytes; evict(); }
    void setWorkers(int count,std::function<void(QString)> hook={})
    { m_pool.setMaxThreadCount(std::max(1,count)); m_hook=std::move(hook); }
    void recordSubmission(double milliseconds,int source);
    int deliveryOrigin() const { return m_origin; }
    void setPlaceholderCount(int count) { m_stats.placeholdersOnScreen=count; }
    std::shared_ptr<const render3d::TextureData> preview(const QString &source,int pixels,QString *version=nullptr);
    void retainRequests(const QSet<QString> &keys);
    // Drop cached textures and cancel queued decodes. Live textures acquired
    // through Request keep their shared ownership in scene controls.
    void clear(bool dropLive=false);
    void collectImages(QHash<qint64,quint64> &images) const;
    [[nodiscard]] std::shared_ptr<const render3d::TextureData> find(const QString &key);
    [[nodiscard]] std::shared_ptr<const render3d::TextureData> placeholder() const { return m_placeholder; }
    bool matches(const QString &key,const std::shared_ptr<const render3d::TextureData> &texture) const
    { return m_live.value(physical(key)).lock()==texture; }
    [[nodiscard]] QString error(const QString &key) const;
    void setBudget(quint64 bytes);
    quint64 budget() const { return m_budget; }
    // False means the writer was busy. Retry only if the shelf is still idle.
    bool prewarmSpines(const QString &path,const QString &alternate,bool last);
    void enableBackgroundWrites() { m_backgroundWrites=true; }
    [[nodiscard]] quint64 bytes() const { return m_bytes; }
    [[nodiscard]] int pendingCount() const { return int(m_queued.size() + m_running.size()); }
signals:
    void dispatched(QString path,int kind,int priority,quint64 batch,quint64 token);
    void pendingChanged();
    void promotedFailure(const QString &key);
    void textureReady(const QString &key);
private:
    struct Entry {
        std::shared_ptr<const render3d::TextureData> texture;
        QString error;
        quint64 bytes=0,lastUse=0;
        bool speculative=false;
    };
    struct DecodeRequest {
        QString path;
        int pixels=0;
        quint64 order=0;
        bool focused=false;
        Kind kind=Kind::Thumbnail;
        QString revision;
        QString alternate,alternateRevision,source;
        int priority=3;
        bool missing=true,speculative=false,batch=false;
        double distance=0;
        quint64 estimate=0;
        std::chrono::steady_clock::time_point queued=std::chrono::steady_clock::now();
        bool precedes(const DecodeRequest &other) const;
    };
    // Workers coalesce after resolving the primary/alternate on disk. All LRU
    // state, subscription changes and signal delivery stay on the GUI thread.
    QMutex m_joinLock;
    QHash<QString,QList<std::pair<QString,quint64>>> m_joined;
    QHash<QString,std::weak_ptr<const render3d::TextureData>> m_resident;
    QHash<QString,QString> m_alias,m_versions;
    QString physical(const QString &key) const { return m_alias.value(key,key); }
    int m_origin=2; // cold, disk, memory
    QSet<QString> m_protected;
    QMap<QString,DecodeRequest> m_batch,m_active;
    std::function<void(QString)> m_hook;
    quint64 m_batchId=0,m_generation=0,m_limit=8*1024*1024;
    quint64 limit() const { return std::min(m_limit,m_budget/4); }
    Request requestImage(const QString &path,const QString &alternatePath,int pixels,bool focused,Kind kind);
    void startDecodes();
    void decode(const QString &key, const DecodeRequest &request);
    void evict();
    bool m_diskDirty=false,m_traceDisk=false;
    QSet<QString> m_keys;
    Statistics m_stats;
    QString m_directory;
    qint64 m_diskBudget=0;
    QHash<QString,QString> m_revisions;
    QThreadPool m_pool,m_writer;
    bool m_asyncWrite=false,m_backgroundWrites=false;
    // Bound queued RGBA data to 32 MiB, in units of 64 KiB.
    QSemaphore m_writeSpace{512};
    double m_traceBase=0;
    QJsonArray m_trace;
    QSet<QString> m_seen,m_predicted;
    QMap<QString,std::weak_ptr<const render3d::TextureData>> m_live;
    QMap<QString,Entry> m_entries;
    QMap<QString, DecodeRequest> m_queued;
    QSet<QString> m_running;
    QSet<QString> m_obsolete;
    std::shared_ptr<const render3d::TextureData> m_placeholder;
    quint64 m_budget=32*1024*1024,m_bytes=0,m_clock=0;
    quint64 m_requestOrder=0;
};
} // namespace darkeye::dvd_scene
