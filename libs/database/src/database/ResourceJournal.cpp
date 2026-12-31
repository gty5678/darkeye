#include "database/ResourceJournal.h"
#include "database/Transaction.h"
#include "database/repositories/WorkRepository.h"

#include <QCryptographicHash>
#include <QFileInfo>
#include <QJsonDocument>
#include <QJsonObject>
#include <QSaveFile>
#include <QSqlQuery>
#include <QTemporaryFile>
#include <QUrl>
#include <filesystem>

namespace darkeye {

bool isManagedImagePath(const QString &directory, const QString &path)
{
    namespace fs = std::filesystem;
    const auto invalid = [](const QString &value) {
        return value.isEmpty() || value.contains(QChar::Null)
            || QDir::fromNativeSeparators(value).split('/').contains("..");
    };
    if (invalid(directory) || invalid(path)) return false;

    const auto absent = [](const QFileInfo &info) {
        std::error_code error;
        const auto status = fs::symlink_status(info.filesystemFilePath(), error);
        return status.type() == fs::file_type::not_found
            && (!error || error == std::errc::no_such_file_or_directory);
    };

    // Imports may create a missing root. Only accept an exact, missing suffix
    // below an accessible directory. Never follow a replacement of the root.
    QFileInfo root(QDir(directory).absolutePath());
    QStringList missing;
    while (!root.exists()) {
        if (root.isRoot() || root.isSymLink() || root.isJunction() || !absent(root)) return false;
        missing.prepend(root.fileName());
        root = QFileInfo(root.absolutePath());
    }
    if (!root.isDir() || root.isSymLink() || root.isJunction() || !root.isReadable()) return false;
    const QString anchor = root.canonicalFilePath();
    if (anchor.isEmpty()) return false;

    // Match the first occurrence of the trusted directory, so a link inside
    // it cannot leave and re-enter the tree. Preserve the original components.
    QList<QFileInfo> parts;
    QFileInfo current(QFileInfo(path).absoluteFilePath());
    for (;;) {
        parts.prepend(current);
        if (current.isRoot()) break;
        const QFileInfo parent(current.absolutePath());
        if (parent.filePath() == current.filePath()) return false;
        current = parent;
    }
    const auto trusted = QFileInfo(anchor).filesystemFilePath();
    bool inside = false;
    for (qsizetype i = 0; i < parts.size(); ++i) {
        const auto &part = parts.at(i);
        if (!inside) {
            std::error_code error;
            if (!part.isDir() || !fs::equivalent(trusted, part.filesystemFilePath(), error)) continue;
            if (part.isSymLink() || part.isJunction()) return false;
            inside = true;
            continue;
        }
        if (part.fileName().contains(':') || part.isSymLink() || part.isJunction()) return false;
        if (!missing.isEmpty()) {
            if (part.fileName() != missing.takeFirst() || !absent(part)) return false;
        } else if (i == parts.size() - 1) {
            return part.exists() ? part.isFile() : absent(part);
        } else if (part.exists() ? !part.isDir() || !part.isReadable() : !absent(part)) {
            return false;
        }
    }
    return false;
}

namespace {
QString databasePath(const QSqlDatabase &database)
{
    const auto name = database.databaseName();
    if (name.startsWith("file:") && database.connectOptions().contains("QSQLITE_OPEN_URI"))
        return QUrl(name).toLocalFile();
    return QFileInfo(name).absoluteFilePath();
}

QString digest(const QString &path)
{
    QFile file(path);
    if (!file.open(QIODevice::ReadOnly)) return {};
    QCryptographicHash hash(QCryptographicHash::Sha256);
    if (!hash.addData(&file) || file.error() != QFileDevice::NoError) return {};
    return QString::fromLatin1(hash.result().toHex());
}

bool referenced(QSqlDatabase db, const ResourceDirectories &roots, const QString &group, const QString &path)
{
    if (group == "workcovers" || group == "fanart")
        return WorkRepository(db).referencesImageFile(path, roots.value("workcovers"),
            roots.value("fanart"), 0, nullptr).value_or(false);
    QSqlQuery query(db);
    if (!query.exec(group == "actressimages" ? "SELECT image_urlA FROM actress" : "SELECT image_url FROM actor"))
        return false;
    while (query.next()) {
        const auto value = query.value(0).toString();
        if (QFileInfo(QDir(roots.value(group)).filePath(value)) == QFileInfo(path)) return true;
    }
    return false;
}
} // namespace

ResourceJournal::ResourceJournal(const QSqlDatabase &database)
    : m_database(databasePath(database)),
      m_directory(QFileInfo(m_database).dir().filePath(".darkeye-op-XXXXXX")),
      m_lock(m_directory.filePath("active.lock"))
{
    if (m_directory.isValid()) m_lock.tryLock();
}

bool ResourceJournal::isValid() const { return m_directory.isValid() && m_lock.isLocked(); }
QString ResourceJournal::filePath(const QString &name) const { return m_directory.filePath(name); }
void ResourceJournal::preserve() { m_directory.setAutoRemove(false); }

bool ResourceJournal::add(const QString &root, const QString &relative, const QString &original,
                          const QString &staged, QString *error)
{
    const QString before = QFileInfo::exists(original) ? digest(original) : QString();
    const QString after = digest(staged);
    if ((before.isEmpty() && QFileInfo::exists(original)) || after.isEmpty()) {
        *error = QStringLiteral("无法验证图片：%1").arg(original);
        return false;
    }
    m_files.append(QJsonObject{{"root", root}, {"path", relative}, {"before", before}, {"after", after}});
    return true;
}

bool ResourceJournal::prepare(QString *error, bool stageConsumedOnInstall)
{
    const QJsonObject record{{"version", 1}, {"id", QFileInfo(m_directory.path()).fileName()},
        {"database", m_database}, {"phase", "prepared"}, {"stageConsumedOnInstall", stageConsumedOnInstall}, {"files", m_files}};
    const QByteArray bytes = QJsonDocument(record).toJson(QJsonDocument::Compact);
    QSaveFile output(filePath("operation.json"));
    if (output.open(QIODevice::WriteOnly) && output.write(bytes) == bytes.size() && output.commit()) return true;
    *error = output.errorString();
    return false;
}

QStringList ResourceJournal::inspect(QSqlDatabase database, const ResourceDirectories &roots, bool repairMissing)
{
    QStringList messages;
    const QFileInfo db(databasePath(database));
    for (const QFileInfo &dir : db.dir().entryInfoList({".darkeye-op-*"}, QDir::Dirs | QDir::Hidden, QDir::Name)) {
        const QDir folder(dir.absoluteFilePath());
        QFile record(folder.filePath("operation.json"));
        messages.append(QStringLiteral("待核对的图片操作：%1").arg(folder.path()));
        if (!isManagedImagePath(db.absolutePath(), record.fileName()) || !record.open(QIODevice::ReadOnly)) continue;
        const auto obj = QJsonDocument::fromJson(record.readAll()).object();
        if (obj.value("version").toInt() != 1 || obj.value("id").toString() != dir.fileName()
            || obj.value("database").toString() != db.absoluteFilePath()) continue;
        QLockFile lock(folder.filePath("active.lock"));
        if (repairMissing && !lock.tryLock()) continue;
        const auto files = obj.value("files").toArray();
        for (qsizetype i = 0; i < files.size(); ++i) {
            const auto entry = files.at(i).toObject();
            const QString group = entry.value("root").toString();
            const QString root = roots.value(group);
            const QString relative = entry.value("path").toString();
            const QString target = QDir(root).absoluteFilePath(relative);
            const QString stage = folder.filePath(QString::number(i));
            const QString backup = stage + ".old";
            if (relative.isEmpty() || QDir::isAbsolutePath(relative)
                || QDir::fromNativeSeparators(relative).split('/').contains("..") || !isManagedImagePath(root, target)
                || !isManagedImagePath(folder.path(), backup) || !isManagedImagePath(folder.path(), stage)) continue;
            messages.append(target);
            if (!repairMissing || !obj.value("stageConsumedOnInstall").toBool() || QFileInfo::exists(target)) continue;
            Transaction guard(database, Transaction::Mode::Immediate);
            if (!guard.isActive()) continue;
            // Both old bytes and the still-uninstalled staged file must be independently verifiable.
            const QString before = entry.value("before").toString();
            const QString after = entry.value("after").toString();
            if (before.size() == 64 && after.size() == 64 && digest(backup) == before && digest(stage) == after
                && referenced(database, roots, group, target)) {
                // Stage on the destination volume and publish without overwriting.
                QTemporaryFile restored(QFileInfo(target).dir().filePath(".import-XXXXXX"));
                QFile source(backup);
                if (!restored.open() || !source.open(QIODevice::ReadOnly)) continue;
                while (!source.atEnd()) {
                    const QByteArray bytes = source.read(65536);
                    if (bytes.isEmpty() || restored.write(bytes) != bytes.size()) break;
                }
                if (!restored.flush()) continue;
                restored.close();
                if (digest(restored.fileName()) == before && restored.rename(target)) {
                    restored.setAutoRemove(false);
                    messages.append(QStringLiteral("已恢复缺失图片：%1").arg(target));
                }
            }
        }
    }
    return messages;
}
} // namespace darkeye
