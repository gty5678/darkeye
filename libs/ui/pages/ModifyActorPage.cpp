#include "ui/pages/ModifyActorPage.h"

#include "darkeye_ui/components/IconButton.h"

#include <QCoreApplication>
#include <QHBoxLayout>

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
    setCancelButtonVisible(false);
    auto *smallActions = new QWidget(this);
    auto *layout = new QHBoxLayout(smallActions);
    layout->setContentsMargins(0, 0, 0, 0);
    auto *remove = new IconButton(QStringLiteral("trash_2"), &themeService(), smallActions);
    remove->setToolTip(QCoreApplication::translate("Darkeye", "移除男优"));
    remove->setAccessibleName(remove->toolTip());
    remove->setProperty("testId", QStringLiteral("ActorDeleteButton"));
    auto *redirect = new IconButton(QStringLiteral("merge"), &themeService(), smallActions);
    redirect->setToolTip(QCoreApplication::translate("Darkeye", "重定向男优"));
    redirect->setAccessibleName(redirect->toolTip());
    redirect->setProperty("testId", QStringLiteral("ActorRedirectButton"));
    layout->addWidget(remove);
    layout->addWidget(redirect);
    layout->addStretch();
    addActionButton(smallActions);
    connect(remove, &QPushButton::clicked, this, [this, remove] {
        confirmPersonDeletion(remove->toolTip());
    });
    connect(redirect, &QPushButton::clicked, this, [this, redirect] {
        chooseRedirectTarget(redirect->toolTip());
    });
}

} // namespace darkeye
