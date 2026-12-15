#pragma once

#include <QDir>
#include <QJsonArray>
#include <QLockFile>
#include <QMap>
#include <QSqlDatabase>
#include <QTemporaryDir>

namespace darkeye {

bool isManagedImagePath(const QString &directory, const QString &path);
using ResourceDirectories = QMap<QString, QString>;

class ResourceJournal final {
public:
    explicit ResourceJournal(const QSqlDatabase &database);
    bool isValid() const;
    QString filePath(const QString &name) const;
    void preserve();
    bool add(const QString &root, const QString &relative, const QString &original,
             const QString &staged, QString *error);
    bool prepare(QString *error, bool stageConsumedOnInstall = true);
    static QStringList inspect(QSqlDatabase database, const ResourceDirectories &roots,
                               bool repairMissing = false);
private:
    QString m_database;
    QTemporaryDir m_directory;
    QLockFile m_lock;
    QJsonArray m_files;
};

} // namespace darkeye
