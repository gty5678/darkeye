#include "ui/dialogs/AddPersonDialog.h"

#include "database/repositories/PersonRepository.h"
#include "darkeye_ui/components/DesignButton.h"
#include "darkeye_ui/components/DesignInput.h"
#include "darkeye_ui/components/DesignLabel.h"
#include "darkeye_ui/theme/IconProvider.h"

#include <QCoreApplication>
#include <QDesktopServices>
#include <QGridLayout>
#include <QMessageBox>
#include <QUrl>
#include <QUrlQuery>

namespace darkeye
{

AddPersonDialog::AddPersonDialog(PersonKind kind, QSqlDatabase publicDatabase, QWidget *parent)
    : QDialog(parent), m_kind(kind), m_publicDatabase(std::move(publicDatabase))
{
    const bool actress = kind == PersonKind::Actress;
    const QString prefix = actress ? QStringLiteral("Actress") : QStringLiteral("Actor");
    setObjectName(QStringLiteral("Add%1Dialog").arg(prefix));
    setWindowTitle(actress ? QCoreApplication::translate("Darkeye", "添加新女优")
                           : QCoreApplication::translate("Darkeye", "添加新男优"));
    setWindowIcon(IconProvider::builtIn(actress ? QStringLiteral("venus") : QStringLiteral("mars"),
                                        QSize(24, 24), QColor(actress ? QStringLiteral("#F44D92")
                                                                     : QStringLiteral("#4DD8F4"))));
    resize(300, 150);

    auto *chineseLabel = new DesignLabel(
        actress ? QCoreApplication::translate("Darkeye", "女优中文名：")
                : QCoreApplication::translate("Darkeye", "男优中文名："), this);
    m_chineseName = new DesignLineEdit(this);
    m_chineseName->setObjectName(prefix + QStringLiteral("ChineseNameInput"));
    auto *japaneseLabel = new DesignLabel(
        actress ? QCoreApplication::translate("Darkeye", "女优日文名：")
                : QCoreApplication::translate("Darkeye", "男优日文名："), this);
    m_japaneseName = new DesignLineEdit(this);
    m_japaneseName->setObjectName(prefix + QStringLiteral("JapaneseNameInput"));

    auto *search = new DesignButton(QCoreApplication::translate("Darkeye", "日文名搜索"), this);
    search->setObjectName(prefix + QStringLiteral("JapaneseSearchButton"));
    auto *commit = new DesignButton(QCoreApplication::translate("Darkeye", "添加"), this);
    commit->setObjectName(prefix + QStringLiteral("CommitButton"));
    commit->setVariant(QStringLiteral("primary"));

    auto *layout = new QGridLayout(this);
    layout->addWidget(chineseLabel, 0, 0);
    layout->addWidget(m_chineseName, 0, 1);
    layout->addWidget(japaneseLabel, 1, 0);
    layout->addWidget(m_japaneseName, 1, 1);
    layout->addWidget(search, 2, 0);
    layout->addWidget(commit, 2, 1);

    connect(search, &QPushButton::clicked, this, &AddPersonDialog::searchJapaneseName);
    connect(commit, &QPushButton::clicked, this, &AddPersonDialog::submit);
    m_chineseName->setFocus(Qt::OtherFocusReason);
}

void AddPersonDialog::submit()
{
    const bool actress = m_kind == PersonKind::Actress;
    const QString chineseName = m_chineseName->text().trimmed();
    const QString japaneseName = m_japaneseName->text().trimmed();
    if (japaneseName.isEmpty())
    {
        QMessageBox::information(this, QCoreApplication::translate("Darkeye", "提示"),
                                 actress ? QCoreApplication::translate("Darkeye", "日文名禁止为空，爬虫会根据日文名爬取信息")
                                         : QCoreApplication::translate("Darkeye", "日文名禁止为空"));
        return;
    }

    QString errorMessage;
    PersonRepository repository(m_publicDatabase);
    const std::optional<qint64> personId =
        repository.create(m_kind, chineseName, japaneseName, &errorMessage);
    if (!personId.has_value())
    {
        if (errorMessage.isEmpty())
            errorMessage = actress ? QCoreApplication::translate("Darkeye", "重复女优")
                                   : QCoreApplication::translate("Darkeye", "重复男优");
        QMessageBox::warning(this, actress ? QCoreApplication::translate("Darkeye", "添加新女优失败")
                                           : QCoreApplication::translate("Darkeye", "添加新男优失败"),
                             errorMessage);
        accept();
        return;
    }

    QMessageBox::information(
        this, actress ? QCoreApplication::translate("Darkeye", "添加新女优成功")
                      : QCoreApplication::translate("Darkeye", "添加新男优成功"),
        QCoreApplication::translate("Darkeye", "中文名: %1\n日文名: %2").arg(chineseName, japaneseName));
    emit personAdded(*personId);
    accept();
}

void AddPersonDialog::searchJapaneseName()
{
    QUrl url;
    QUrlQuery query;
    if (m_kind == PersonKind::Actress) {
        url = QUrl(QStringLiteral("https://www.minnano-av.com/search_result.php"));
        query.addQueryItem(QStringLiteral("search_scope"), QStringLiteral("actress"));
        query.addQueryItem(QStringLiteral("search_word"), m_japaneseName->text());
        query.addQueryItem(QStringLiteral("search"), QStringLiteral(" Go"));
    } else {
        url = QUrl(QStringLiteral("https://avdanyuwiki.com/"));
        query.addQueryItem(QStringLiteral("s"), m_japaneseName->text());
    }
    url.setQuery(query);
    QDesktopServices::openUrl(url);
}

} // namespace darkeye
