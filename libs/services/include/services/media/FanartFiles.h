#pragma once

#include <QString>
#include <QList>
#include <QSet>

namespace darkeye {
struct FanartEntry final
{
    QString url;
    QString file;
    QString localPath;
    qint64 id = 0;

    [[nodiscard]] QString resolvedPath(const QString &fanartDirectory,
                                       const QString &legacyCoverDirectory) const;
    bool operator==(const FanartEntry &) const = default;
};

} // namespace darkeye


namespace darkeye::fanart
{

void sortNumberedEntries(const QString &serial, QList<FanartEntry> &entries);
bool parseJson(const QString &json, QList<FanartEntry> *entries, QString *errorMessage = nullptr);
QString toJson(const QList<FanartEntry> &entries);
bool finalize(const QString &directory, const QString &serial, const QList<FanartEntry> &entries,
              const QSet<QString> &stagedJpegs, QList<FanartEntry> *result,
              QStringList *createdFiles, QString *errorMessage);

QString filePrefix(const QString &serial);
QString storeImage(const QString &directory, const QString &serial, qsizetype position,
                   const QString &source, QString *error, bool alreadyJpeg = false);

} // namespace darkeye::fanart
