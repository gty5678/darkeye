#include "ui/components/ExternalNavigation.h"
#include "darkeye_ui/theme/Spacing.h"

#include "darkeye_ui/components/DesignButton.h"
#include "darkeye_ui/components/ToastNotification.h"
#include "domain/SerialNumber.h"
#include "settings/Paths.h"
#include "utils/MediaUtils.h"

#include <QCoreApplication>
#include <QDesktopServices>
#include <QFile>
#include <QGridLayout>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QLabel>
#include <QScrollArea>
#include <QUrl>

namespace darkeye
{

QWidget *createExternalNavigation(QWidget *parent, std::function<QString()> currentSerialNumber,
                                  ThemeService *themes)
{
    const QString configPath = settings::Paths().crawlerNavButtonsFile();
    QFile file(configPath);
    if (!file.open(QIODevice::ReadOnly))
    {
        auto *message = new QLabel(QCoreApplication::translate("Darkeye", "未找到 crawler_nav_buttons.json"), parent);
        message->setAlignment(Qt::AlignCenter);
        return message;
    }
    QJsonParseError parseError;
    const QJsonDocument document = QJsonDocument::fromJson(file.readAll(), &parseError);
    if (!document.isArray())
    {
        auto *message = new QLabel(QCoreApplication::translate("Darkeye", "导航配置格式无效：%1").arg(parseError.errorString()),
                                   parent);
        message->setWordWrap(true);
        return message;
    }
    // 与 Python CrawlerManualNavPage 相同：按钮网格位于滚动区内，不能把 MyADS 窗格
    // 的最小高度顶大。
    auto *scroll = new QScrollArea(parent);
    scroll->setWidgetResizable(true);
    scroll->setHorizontalScrollBarPolicy(Qt::ScrollBarAlwaysOff);
    scroll->setVerticalScrollBarPolicy(Qt::ScrollBarAsNeeded);
    scroll->setFrameShape(QFrame::NoFrame);
    auto *gridHost = new QWidget(scroll);
    auto *grid = new QGridLayout(gridHost);
    grid->setContentsMargins(0, 0, 0, 0);
    grid->setSpacing(Spacing::XS);
    constexpr int columns = 2;
    int count = 0;
    for (const QJsonValue &value : document.array())
    {
        const QJsonObject config = value.toObject();
        const QString name = config.value(QStringLiteral("name")).toString().trimmed();
        const QString templateUrl = config.value(QStringLiteral("url")).toString().trimmed();
        if (name.isEmpty() || templateUrl.isEmpty()) continue;
        auto *button = new DesignButton(name, gridHost);
        button->setToolTip(config.value(QStringLiteral("description")).toString());
        grid->addWidget(button, count / columns, count % columns);
        ++count;
        QObject::connect(button, &QPushButton::clicked, scroll, [scroll, currentSerialNumber, themes, config, templateUrl] {
            QString url = templateUrl;
            if (url.contains(QStringLiteral("{serial}")))
            {
                QString serial = currentSerialNumber();
                const QString transform = config.value(QStringLiteral("serial_transform")).toString();
                if (transform == QStringLiteral("fanza")) serial = serial::convertFanza(serial);
                else if (transform == QStringLiteral("supjav") && serial.startsWith(QStringLiteral("FC2-"), Qt::CaseInsensitive))
                    serial = serial.section('-', -1);
                if (serial.isEmpty())
                {
                    Toast::showWarning(scroll->window(), QCoreApplication::translate("Darkeye", "请输入番号后再打开此链接"), themes);
                    return;
                }
                url.replace(QStringLiteral("{serial}"), QString::fromUtf8(QUrl::toPercentEncoding(serial)));
            }
            if (!QDesktopServices::openUrl(QUrl(url)))
                Toast::showError(scroll->window(), QCoreApplication::translate("Darkeye", "无法打开链接"), themes);
        });
    }
    auto *reveal = new DesignButton(QCoreApplication::translate("Darkeye", "定位 JSON 配置文件"), gridHost);
    reveal->setToolTip(QCoreApplication::translate("Darkeye", "在文件管理器中选中 crawler_nav_buttons.json"));
    const int revealRow = (count + columns - 1) / columns;
    grid->addWidget(reveal, revealRow, 0, 1, columns);
    grid->setRowStretch(revealRow + 1, 1);
    QObject::connect(reveal, &QPushButton::clicked, scroll, [scroll, themes, configPath] {
        if (!utils::revealInFileManager(configPath))
            Toast::showError(scroll->window(), QCoreApplication::translate("Darkeye", "无法打开配置文件位置"), themes);
    });
    scroll->setWidget(gridHost);
    return scroll;
}

}
