#pragma once

#include <QNetworkRequest>

namespace darkeye::cover_maker {

QNetworkRequest upscaleRequest(const QUrl &url, int timeout, const QString &token = {});

}
