#include "ui/pages/ModifyActorPage.h"

#include "darkeye_ui/components/DesignButton.h"
#include "darkeye_ui/components/DesignComboBox.h"
#include "darkeye_ui/components/ToastNotification.h"
#include "settings/Settings.h"

#include <QCompleter>
#include <QCoreApplication>
#include <QDialog>
#include <QDialogButtonBox>
#include <QLabel>
#include <QLineEdit>
#include <QVBoxLayout>

#include <limits>

namespace darkeye
{

ModifyActorPage::ModifyActorPage(QSqlDatabase database, ThemeService &themes,
                                 QString imageDirectory, QWidget *parent,
                                 QString coverDirectory, QString navConfigFile)
    : PersonEditorPage(std::move(database), themes, std::move(imageDirectory), parent,
                       std::move(coverDirectory)), m_navConfigFile(std::move(navConfigFile))
{
    setObjectName(QStringLiteral("ModifyActorPage"));
}

void ModifyActorPage::buildEditorActions()
{
    configureAvatar(QCoreApplication::translate("Darkeye", "男优头像"), QCoreApplication::translate("Darkeye", "把男优头像拖进来"));
    addExternalLinksPanel(std::move(m_navConfigFile), QStringLiteral("Actor"));
    addNameTranslationActions(QStringLiteral("Actor"));
    auto *remove = new DesignButton(QCoreApplication::translate("Darkeye", "移除男优"), this);
    remove->setProperty("testId", QStringLiteral("ActorDeleteButton"));
    addActionButton(remove);
    connect(remove, &QPushButton::clicked, this, [this, remove] {
        confirmPersonDeletion(remove->text());
    });
    auto *redirect = new DesignButton(QCoreApplication::translate("Darkeye", "重定向男优"), this);
    redirect->setProperty("testId", QStringLiteral("ActorRedirectButton"));
    addActionButton(redirect);
    connect(redirect, &QPushButton::clicked, this, &ModifyActorPage::chooseRedirectTarget);
}

void ModifyActorPage::chooseRedirectTarget()
{
    const qint64 sourceId = personId();
    if (sourceId <= 0)
        return;

    PersonSearch search;
    search.kind = PersonKind::Actor;
    search.interfaceLocale = settings::activeInterfaceLocale();
    search.limit = std::numeric_limits<int>::max();
    QString errorMessage;
    const auto actors = personRepository().search(search, &errorMessage);
    if (!errorMessage.isEmpty())
    {
        Toast::showWarning(window(), errorMessage, &themeService());
        return;
    }

    QDialog dialog(this);
    dialog.setObjectName(QStringLiteral("ActorRedirectDialog"));
    dialog.setWindowTitle(QCoreApplication::translate("Darkeye", "重定向男优"));
    dialog.setMinimumWidth(440);
    auto *layout = new QVBoxLayout(&dialog);
    auto *description = new QLabel(QCoreApplication::translate(
        "Darkeye", "当前男优的已保存姓名将追加为别名，关联作品将转给保留的男优。当前男优的其余资料和头像将删除。"), &dialog);
    description->setWordWrap(true);
    layout->addWidget(description);

    auto *target = new DesignComboBox(&dialog);
    target->setObjectName(QStringLiteral("ActorRedirectTarget"));
    target->setEditable(true);
    target->setInsertPolicy(QComboBox::NoInsert);
    target->lineEdit()->setPlaceholderText(QCoreApplication::translate("Darkeye", "请选择保留%1")
                                           .arg(QCoreApplication::translate("Darkeye", "男优")));
    target->completer()->setCompletionMode(QCompleter::PopupCompletion);
    target->completer()->setFilterMode(Qt::MatchContains);
    for (const PersonSummary &actor : actors)
    {
        if (actor.id == sourceId)
            continue;
        QString name = actor.name;
        if (!actor.alternateNames.isEmpty())
            name += QStringLiteral(" / ") + actor.alternateNames.join(QStringLiteral(" / "));
        target->addItem(QStringLiteral("%1 (#%2)").arg(name).arg(actor.id), actor.id);
    }
    target->setCurrentIndex(-1);
    layout->addWidget(target);
    auto *buttons = new QDialogButtonBox(QDialogButtonBox::Ok | QDialogButtonBox::Cancel, &dialog);
    layout->addWidget(buttons);
    auto *confirm = buttons->button(QDialogButtonBox::Ok);
    confirm->setText(QCoreApplication::translate("Darkeye", "确认重定向"));
    confirm->setAutoDefault(false);
    buttons->button(QDialogButtonBox::Cancel)->setDefault(true);
    const auto selectedId = [target] {
        return target->currentText() == target->itemText(target->currentIndex())
            ? target->currentData().toLongLong() : 0;
    };
    const auto updateConfirm = [confirm, selectedId] {
        confirm->setEnabled(selectedId() > 0);
    };
    updateConfirm();
    connect(target, &QComboBox::editTextChanged, &dialog, updateConfirm);
    connect(target, &QComboBox::currentIndexChanged, &dialog, updateConfirm);
    connect(buttons, &QDialogButtonBox::accepted, &dialog, &QDialog::accept);
    connect(buttons, &QDialogButtonBox::rejected, &dialog, &QDialog::reject);
    if (dialog.exec() == QDialog::Accepted && personId() == sourceId && selectedId() > 0)
        redirectCurrentActor(selectedId());
}

} // namespace darkeye
