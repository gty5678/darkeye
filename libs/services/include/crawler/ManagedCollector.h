#pragma once

#include <QHash>
#include <QObject>
#include <QUrl>

class QProcess;

namespace darkeye
{

/// Owns the optional external Collector process for the lifetime of Darkeye.
class ManagedCollector final : public QObject
{
    Q_OBJECT

public:
    enum class StopResult { Stopped, NotFound, Failed };

    explicit ManagedCollector(QObject *parent = nullptr);
    ~ManagedCollector() override;

    bool start(const QString &executable, QString *errorMessage = nullptr);
    bool startDetached(const QString &executable);
    StopResult stopRunning(const QString &configuredExecutable);
    void stop(int gracefulTimeoutMilliseconds = 3000);
    [[nodiscard]] bool isRunning() const noexcept;

signals:
    void started(qint64 processId);
    void stopped();
    void failed(const QString &errorMessage);

private:
    QProcess *m_process = nullptr;
    QHash<qint64, QString> m_detachedExecutables;
};

QString collectorBridgeUrl(const QUrl &workApi);
QUrl collectorProbeUrl(const QUrl &workApi);
ManagedCollector &collectorRuntime();

} // namespace darkeye
