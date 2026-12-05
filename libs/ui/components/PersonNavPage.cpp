#include "ui/components/PersonNavPage.h"

#include "darkeye_ui/components/DesignButton.h"
#include "utils/MediaUtils.h"

#include <QCoreApplication>
#include <QDesktopServices>
#include <QFile>
#include <QFileInfo>
#include <QGridLayout>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QRegularExpression>
#include <QUrl>

#include <algorithm>

namespace darkeye
{

PersonNavPage::PersonNavPage(QString configFile, const QString &testIdPrefix,
                             NameProvider names, QWidget *parent)
    : QWidget(parent), m_configFile(std::move(configFile)), m_names(std::move(names))
{
    if (m_configFile.isEmpty())
        return;

    auto *layout = new QGridLayout(this);
    layout->setContentsMargins(0, 0, 0, 0);
    QFile file(m_configFile);
    const QJsonArray buttons = file.open(QIODevice::ReadOnly)
        ? QJsonDocument::fromJson(file.readAll()).array() : QJsonArray{};

    constexpr int columns = 2;
    for (qsizetype index = 0; index < buttons.size(); ++index)
    {
        const QJsonObject config = buttons.at(index).toObject();
        const QString title = config.value(QStringLiteral("name")).toString().trimmed();
        if (title.isEmpty())
            continue;
        auto *button = new DesignButton(title, this);
        button->setToolTip(config.value(QStringLiteral("description")).toString());
        button->setProperty("testId", testIdPrefix + QStringLiteral("ExternalLinkButton"));
        connect(button, &QPushButton::clicked, this, [this, config] { openLink(config); });
        layout->addWidget(button, index / columns, index % columns);
    }
    auto *reveal = new DesignButton(QCoreApplication::translate("Darkeye", "定位 JSON 配置文件"), this);
    reveal->setProperty("testId", testIdPrefix + QStringLiteral("NavConfigButton"));
    reveal->setToolTip(QCoreApplication::translate("Darkeye", "在文件管理器中选中 %1；其他系统则打开其所在文件夹")
                           .arg(QFileInfo(m_configFile).fileName()));
    connect(reveal, &QPushButton::clicked, this, [this] {
        utils::revealInFileManager(m_configFile);
    });
    layout->addWidget(reveal, (buttons.size() + columns - 1) / columns, 0, 1, columns);
}

void PersonNavPage::openLink(const QJsonObject &config) const
{
    QString url = config.value(QStringLiteral("url")).toString().trimmed();
    if (url.isEmpty())
        return;
    if (url.startsWith(QStringLiteral("www."), Qt::CaseInsensitive))
        url.prepend(QStringLiteral("https://"));
    static const QRegularExpression tokenPattern(QStringLiteral("\\{([^{}]+)\\}"));
    QRegularExpressionMatchIterator matches = tokenPattern.globalMatch(url);
    while (matches.hasNext())
    {
        const QString token = matches.next().captured(1);
        if (token != QStringLiteral("jp_name") && token != QStringLiteral("cn_name"))
            return;
    }

    const QJsonArray quoted = config.value(QStringLiteral("quote")).toArray();
    const auto replace = [&url, &quoted](const QString &token, const QString &value) {
        if (url.contains(QStringLiteral("{%1}").arg(token)) && value.isEmpty())
            return false;
        const bool shouldQuote = std::any_of(quoted.begin(), quoted.end(), [&token](const QJsonValue &item) {
            return item.toString() == token;
        });
        url.replace(QStringLiteral("{%1}").arg(token), shouldQuote ? QString::fromUtf8(QUrl::toPercentEncoding(value)) : value);
        return true;
    };
    const auto [japaneseName, chineseName] = m_names();
    if (!replace(QStringLiteral("jp_name"), japaneseName) ||
        !replace(QStringLiteral("cn_name"), chineseName))
        return;
    QDesktopServices::openUrl(QUrl::fromEncoded(url.toUtf8()));
}

} // namespace darkeye
