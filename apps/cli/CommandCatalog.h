#pragma once

#include <QJsonObject>
#include <QMap>
#include <QStringList>

namespace darkeye::cli {

struct Command {
    QString syntax;
    QString description;
    QStringList options;
    bool readOnly;
    QString example;
};

const QMap<QString, Command> &commands();
QJsonObject versionInfo();
QJsonObject capabilities();
QString help(const QString &topic);

}
