#pragma once

#include <QByteArray>
#include <QUrl>
#include <optional>

class QNetworkAccessManager;
class QWidget;

namespace darkeye {

// A cancelled transfer returns nullopt with an empty error.
std::optional<QByteArray> downloadResource(QNetworkAccessManager &network, const QUrl &url,
                                          qint64 limit, const QString &title, const QString &label,
                                          QWidget *parent, QString &error);

} // namespace darkeye
