#pragma once
#include "render3d/Material.h"
#include <QObject>
#include <QThreadPool>
#include <QMap>
#include <QSet>
#include <functional>

namespace darkeye::dvd_scene {
class CoverTextureCache final: public QObject {
    Q_OBJECT
public:
    enum class Kind { Thumbnail, Original, Shelf, Spine };
    struct Statistics {
        quint64 requests[4]{}, decodes=0, diskHits=0, failures=0, placeholders=0, outputBytes=0;
        quint64 packedBytes=0, equivalentBytes=0;
        QSize lastSize;
        quint64 obsoleteBytes=0,prefetchHits=0,wastedBytes=0,maxQueue=0;
        QList<double> latencyMs[3];
        int placeholdersOnScreen=0;
    };
    Statistics statistics() const { return m_stats; }
    void setDiskCache(QString directory,qint64 budget=256LL*1024*1024);
    void invalidate(const QString &path);
    struct Request { QString key; std::shared_ptr<const render3d::TextureData> texture; QString sourceVersion; };
    explicit CoverTextureCache(QObject *parent=nullptr);
    ~CoverTextureCache() override;
    Request requestOriginal(const QString &path,const QString &alternatePath={},bool focused=false);
    Request request(const QString &path,int pixels=256,const QString &alternatePath={});
    Request requestShelf(const QString &path,int height,const QString &alternatePath={});
    Request requestSpine(const QString &path,int height,const QString &alternatePath={});
    void beginBatch() { m_batch.clear(); }
    Request demand(const QString &path,const QString &alternate,int pixels,Kind kind,
                   int priority,bool missing,double distance,bool speculative=false);
    void endBatch();
    void resetDescriptors() { ++m_generation; }
    int foregroundCount() const;
    void setPrefetchBudget(quint64 bytes) { m_limit=bytes; evict(); }
    void setWorkers(int count,std::function<void(QString)> hook={})
    { m_pool.setMaxThreadCount(std::max(1,count)); m_hook=std::move(hook); }
    void recordSubmission(double milliseconds,int source);
    int deliveryOrigin() const { return m_origin; }
    void setPlaceholderCount(int count) { m_stats.placeholdersOnScreen=count; }
    std::shared_ptr<const render3d::TextureData> preview(const QString &source,int pixels);
    void retainRequests(const QSet<QString> &keys);
    // Drop cached textures and cancel queued decodes. Live textures acquired
    // through Request keep their shared ownership in scene controls.
    void clear();
    [[nodiscard]] std::shared_ptr<const render3d::TextureData> find(const QString &key);
    [[nodiscard]] std::shared_ptr<const render3d::TextureData> placeholder() const { return m_placeholder; }
    [[nodiscard]] QString error(const QString &key) const;
    void setBudget(quint64 bytes);
    [[nodiscard]] quint64 bytes() const { return m_bytes; }
    [[nodiscard]] int pendingCount() const { return int(m_queued.size() + m_running.size()); }
signals:
    void pendingChanged();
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
        bool precedes(const DecodeRequest &other) const;
    };
    int m_origin=2; // cold, disk, memory
    QMap<QString,DecodeRequest> m_batch,m_active;
    std::function<void(QString)> m_hook;
    quint64 m_generation=0,m_limit=8*1024*1024;
    quint64 limit() const { return std::min(m_limit,m_budget/4); }
    Request requestImage(const QString &path,const QString &alternatePath,int pixels,bool focused,Kind kind);
    void startDecodes();
    void decode(const QString &key, const DecodeRequest &request);
    void evict();
    bool m_diskDirty=false;
    Statistics m_stats;
    QString m_directory;
    qint64 m_diskBudget=0;
    QHash<QString,QString> m_revisions;
    QThreadPool m_pool;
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
