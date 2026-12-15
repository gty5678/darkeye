#include "ui/pages/ModifyActressPage.h"

#include "darkeye_ui/components/DesignButton.h"
#include "darkeye_ui/components/IconButton.h"
#include "darkeye_ui/components/ToastNotification.h"
#include "services/capture/ActressSyncService.h"
#include "services/media/ImageFetchService.h"
#include "settings/Settings.h"

#include <QCoreApplication>
#include <QFile>
#include <QLabel>
#include <QHBoxLayout>
#include <QUrl>
#include <QUuid>

namespace darkeye
{

ModifyActressPage::ModifyActressPage(QSqlDatabase database, ThemeService &themes,
                                     QString imageDirectory, QWidget *parent,
                                     QString coverDirectory, QString navConfigFile,
                                     QString privateDatabasePath)
    : PersonEditorPage(database, themes, std::move(imageDirectory), parent,
                       std::move(coverDirectory)),
      m_database(std::move(database)), m_navConfigFile(std::move(navConfigFile)),
      m_privateDatabasePath(std::move(privateDatabasePath))
{
    setObjectName(QStringLiteral("ModifyActressPage"));
}

void ModifyActressPage::buildEditorActions()
{
    auto &themes = themeService();
    configureAvatar(QCoreApplication::translate("Darkeye", "女优头像"), QCoreApplication::translate("Darkeye", "把女优头像拖进来"));
    m_sync = new ActressSyncService(m_database, settings::crawler().actressApiBaseUrl, {}, {}, this);
    m_avatarFetch = new ImageFetchService(settings::crawler().coverFetchApiUrl, this);
    connect(m_sync, &ActressSyncService::finished, this,
            [this, &themes](const ActressSyncResult &result)
    {
        if (result.actressId != personId())
            return;
        if (!result.succeeded)
        {
            Toast::showError(window(), QCoreApplication::translate("Darkeye", "女优采集失败：%1").arg(result.errorMessage),
                             &themes);
            return;
        }
        QString errorMessage;
        if (!applyCapture(result.capture, &errorMessage))
        {
            Toast::showWarning(window(), errorMessage, &themes);
            return;
        }
        Toast::showSuccess(window(), QCoreApplication::translate("Darkeye", "已填入采集资料，请核对后提交修改"), &themes);
    });
    connect(m_avatarFetch, &ImageFetchService::requestFinished, this,
            [this, &themes](quint64 requestId, bool succeeded, const QString &destination,
                            const QString &errorMessage)
    {
        if (requestId != m_avatarFetchRequestId)
            return;
        m_avatarFetchRequestId = 0;
        const bool belongsToCurrentPerson = m_avatarFetchPersonId == personId();
        m_avatarFetchPersonId = 0;
        if (!belongsToCurrentPerson || !allowsCapturedAvatar())
        {
            if (succeeded)
                QFile::remove(destination);
            return;
        }
        if (!succeeded)
        {
            Toast::showWarning(window(), QCoreApplication::translate("Darkeye", "女优头像下载失败：%1").arg(errorMessage),
                               &themes);
            return;
        }
        setCapturedAvatar(destination);
        Toast::showSuccess(window(), QCoreApplication::translate("Darkeye", "已下载头像，请核对后提交修改"), &themes);
    });

    addExternalLinksPanel(std::move(m_navConfigFile), QStringLiteral("Actress"));

    setCancelButtonVisible(false);
    auto *crawlerUpdate = new DesignButton(QCoreApplication::translate("Darkeye", "爬虫尝试更新(需手动提交)"), this);
    crawlerUpdate->setProperty("testId", QStringLiteral("ActressCrawlerUpdateButton"));
    crawlerUpdate->setToolTip(QCoreApplication::translate("Darkeye", "从 Minnano AV 采集资料并填入当前表单；需要手动提交"));
    auto *openMinnano = new DesignButton(QCoreApplication::translate("Darkeye", "跳转手动选择(需手动提交)"), this);
    openMinnano->setProperty("testId", QStringLiteral("ActressManualMinnanoButton"));
    openMinnano->setToolTip(QCoreApplication::translate("Darkeye", "当搜索结果有多名女优时，打开 Minnano 手动确认"));
    auto *smallActions = new QWidget(this);
    auto *smallActionsLayout = new QHBoxLayout(smallActions);
    smallActionsLayout->setContentsMargins(0, 0, 0, 0);
    auto *show = new IconButton(QStringLiteral("eye"), &themes, smallActions);
    show->setToolTip(QCoreApplication::translate("Darkeye", "查看女优详情"));
    show->setProperty("testId", QStringLiteral("ActressShowButton"));
    auto *remove = new IconButton(QStringLiteral("trash_2"), &themes, smallActions);
    remove->setToolTip(QCoreApplication::translate("Darkeye", "删除女优"));
    remove->setProperty("testId", QStringLiteral("ActressDeleteButton"));
    auto *redirect = new IconButton(QStringLiteral("merge"), &themes, smallActions);
    redirect->setToolTip(QCoreApplication::translate("Darkeye", "重定向%1")
                         .arg(QCoreApplication::translate("Darkeye", "女优")));
    redirect->setAccessibleName(redirect->toolTip());
    redirect->setProperty("testId", QStringLiteral("ActressRedirectButton"));
    smallActionsLayout->addWidget(show);
    smallActionsLayout->addWidget(remove);
    smallActionsLayout->addWidget(redirect);
    smallActionsLayout->addStretch();
    addActionButton(crawlerUpdate);
    addNameTranslationActions(QStringLiteral("Actress"));
    addActionButton(openMinnano);
    addActionButton(smallActions);
    connect(crawlerUpdate, &QPushButton::clicked, this, [this, &themes] {
        if (!m_sync->fetchCapture(personId()))
            Toast::showWarning(window(), QCoreApplication::translate("Darkeye", "无法开始女优采集：请确认日文名或稍后重试"),
                               &themes);
    });
    connect(openMinnano, &QPushButton::clicked, this, [this] {
        const QString name = primaryJapaneseName();
        if (personId() > 0 && !name.isEmpty())
            emit manualCaptureRequested(personId(), QUrl(QStringLiteral("https://www.minnano-av.com/search_result.php?search_scope=actress&search_word=%1&search=+Go")
                                                .arg(QString::fromUtf8(QUrl::toPercentEncoding(name)))));
    });
    connect(show, &QPushButton::clicked, this, [this] {
        if (personId() > 0) emit personViewRequested(PersonKind::Actress, personId());
    });
    connect(remove, &QPushButton::clicked, this, [this, remove] {
        confirmPersonDeletion(remove->toolTip());
    });
    connect(redirect, &QPushButton::clicked, this, [this, redirect] {
        chooseRedirectTarget(redirect->toolTip(), m_privateDatabasePath);
    });
}

bool ModifyActressPage::loadActress(qint64 actressId)
{
    return loadPerson(PersonKind::Actress, actressId);
}

bool ModifyActressPage::applyCapture(const QJsonObject &payload, QString *errorMessage)
{
    initialize();
    if (personId() <= 0)
    {
        if (errorMessage != nullptr)
            *errorMessage = QCoreApplication::translate("Darkeye", "当前没有正在编辑的女优");
        return false;
    }
    const QJsonObject context = payload.value(QStringLiteral("context")).toObject();
    const qint64 contextualId =
        context.value(QStringLiteral("actress_id")).toVariant().toLongLong();
    if (contextualId > 0 && contextualId != personId())
    {
        if (errorMessage != nullptr)
            *errorMessage = QCoreApplication::translate("Darkeye", "采集上下文与当前编辑女优不一致，已忽略");
        return false;
    }
    const QJsonObject payloadData = payload.value(QStringLiteral("data")).toObject();
    const QJsonObject capture = payloadData.isEmpty() ? payload : payloadData;
    if (capture.isEmpty())
    {
        if (errorMessage != nullptr)
            *errorMessage = QCoreApplication::translate("Darkeye", "采集结果为空");
        return false;
    }
    applyActressCaptureFields(capture);
    downloadCapturedAvatar(capture);
    return true;
}

void ModifyActressPage::downloadCapturedAvatar(const QJsonObject &capture)
{
    if (!m_avatarDownloads.isValid() || !allowsCapturedAvatar())
        return;
    const QUrl source(capture.value(QStringLiteral("头像地址")).toString().trimmed());
    if (!source.isValid() || source.scheme().isEmpty())
        return;
    if (m_avatarFetchRequestId != 0)
        m_avatarFetch->cancel(m_avatarFetchRequestId);
    const QString destination = m_avatarDownloads.filePath(
        QUuid::createUuid().toString(QUuid::Id128) + QStringLiteral(".jpg"));
    m_avatarFetchRequestId = m_avatarFetch->fetchToJpeg(source, destination);
    m_avatarFetchPersonId = personId();
}

} // namespace darkeye
