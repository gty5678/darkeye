#include <QCoreApplication>
#include "ui/pages/ModifyActorPage.h"

namespace darkeye
{

ModifyActorPage::ModifyActorPage(QSqlDatabase database, ThemeService &themes,
                                 QString imageDirectory, QWidget *parent,
                                 QString coverDirectory)
    : PersonEditorPage(std::move(database), themes, std::move(imageDirectory), parent,
                       std::move(coverDirectory))
{
    setObjectName(QStringLiteral("ModifyActorPage"));
}

void ModifyActorPage::buildEditorActions()
{
    configureAvatar(QCoreApplication::translate("Darkeye", "男优头像"), QCoreApplication::translate("Darkeye", "把男优头像拖进来"));
}

} // namespace darkeye
