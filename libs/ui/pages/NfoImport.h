#pragma once

#include "settings/Paths.h"
#include <QSqlDatabase>
#include <QStringList>
#include <QList>
#include <functional>
#include <optional>

namespace darkeye::nfo
{
struct ParsedNfo final
{
    struct Cast final { QString name; QString thumb; };
    struct Fanart final { QString url; QString file; };
    QString serial, title, plot, director, releaseDate, notes, studio, series;
    std::optional<int> runtime;
    QStringList genres, tags, coverCandidates;
    QList<Cast> cast;
    QList<Fanart> fanart;
};

enum class ImportMode { AddOnly, FillMissing, Merge, Preview };
enum class Status { New, Existing, Conflict, Invalid };
enum class Field { Title, Plot, Director, Date, Notes, Runtime, Maker, Label, Series,
                   Cast, Tags, Cover, Fanart };

struct Difference final
{
    Field field;
    QString local, incoming;
    bool apply;
    bool conflict = false;
    bool operator==(const Difference &) const = default;
};

struct ImportEntry final
{
    QString path;
    std::optional<ParsedNfo> parsed;
    Status status = Status::Invalid;
    QString message;
    qint64 workId = 0;
    QList<Difference> differences;
    bool actionable = false;
};

struct ImportReport final
{
    enum class Outcome { Added, Updated, Failed, Skipped, Pending };
    qsizetype added = 0, updated = 0, failed = 0, skipped = 0, pending = 0;
    QStringList lines, retryFiles;
    void append(const ImportEntry &entry, Outcome outcome, const QString &message = {});
};

using ScanCancelled = std::function<bool()>;
QString fieldLabel(Field field);
QList<ImportEntry> preflight(QSqlDatabase database, const QStringList &files, bool mdcz,
                             ImportMode mode, QString *error, const ScanCancelled &cancelled = {});
bool applyEntry(QSqlDatabase database, const ImportEntry &entry, bool mdcz, ImportMode mode,
                const settings::Paths &paths, QString *message);

std::optional<ParsedNfo> parseNfo(const QString &path, bool mdcz, QString *error);
QString resolveLocalImage(const QString &source);
QString pickCover(const ParsedNfo &nfo);
bool isBlockedImage(const QString &source);
} // namespace darkeye::nfo
