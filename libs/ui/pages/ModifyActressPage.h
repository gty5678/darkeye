#pragma once

#include <QTemporaryDir>

#include "ui/pages/PersonEditorPage.h"

#include <QJsonObject>

class QUrl;

namespace darkeye
{

class ActressSyncService;
class ImageFetchService;

class ModifyActressPage final : public PersonEditorPage
{
    Q_OBJECT

public:
    explicit ModifyActressPage(QSqlDatabase database, ThemeService &themes,
                               QString imageDirectory, QWidget *parent = nullptr,
                               QString coverDirectory = {}, QString navConfigFile = {},
                               QString privateDatabasePath = {});

    bool loadActress(qint64 actressId);
    /// Applies a browser/Collector capture to the open form without saving it.
    bool applyCapture(const QJsonObject &payload, QString *errorMessage = nullptr);

signals:
    void manualCaptureRequested(qint64 actressId, const QUrl &url);

private:
    void buildEditorActions() override;
    void downloadCapturedAvatar(const QJsonObject &capture);

    QSqlDatabase m_database;
    QString m_navConfigFile;
    QString m_privateDatabasePath;
    ActressSyncService *m_sync = nullptr;
    ImageFetchService *m_avatarFetch = nullptr;
    QTemporaryDir m_avatarDownloads;
    quint64 m_avatarFetchRequestId = 0;
    qint64 m_avatarFetchPersonId = 0;
};

} // namespace darkeye
