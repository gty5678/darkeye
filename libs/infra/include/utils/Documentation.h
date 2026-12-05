#pragma once

#include "settings/Settings.h"

#include <QUrl>
#include <QtGlobal>

namespace darkeye::utils {

inline QUrl projectRepositoryUrl()
{
    return QUrl(QStringLiteral("https://github.com/gty5678/darkeye"));
}

// Override for a local MkDocs preview, e.g. http://127.0.0.1:8000/darkeye/.
inline QUrl documentationUrl(const QString &page = QStringLiteral("usage/"))
{
    QString base = qEnvironmentVariable("DARKEYE_DOCS_URL").trimmed();
    if (base.isEmpty())
        base = QStringLiteral("https://gty5678.github.io/darkeye/");
    if (!base.endsWith(QLatin1Char('/')))
        base += QLatin1Char('/');

    QString languagePath;
    const QString locale = settings::activeInterfaceLocale();
    if (locale == QStringLiteral("zh_TW"))
        languagePath = QStringLiteral("zh-TW/");
    else if (locale == QStringLiteral("ja") || locale == QStringLiteral("ko"))
        languagePath = locale + QLatin1Char('/');

    return QUrl(base).resolved(QUrl(languagePath)).resolved(QUrl(page));
}

inline QUrl changelogUrl()
{
    return documentationUrl(QStringLiteral("CHANGELOG/"));
}

} // namespace darkeye::utils
