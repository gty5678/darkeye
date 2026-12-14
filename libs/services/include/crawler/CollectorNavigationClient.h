#pragma once

#include <QObject>

class QNetworkAccessManager;

namespace darkeye
{
class CollectorNavigationClient final : public QObject
{
    Q_OBJECT
public:
    using QObject::QObject;
    void openActress(const QUrl &workApi, qint64 actressId, const QUrl &url);

signals:
    void navigationFailed();

private:
    QNetworkAccessManager *m_network = nullptr;
};
} // namespace darkeye
