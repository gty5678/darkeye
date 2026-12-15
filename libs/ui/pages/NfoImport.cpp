#include "ui/pages/NfoImport.h"
#include "services/media/SpineThumbnail.h"
#include "services/media/FanartFiles.h"
#include "database/Transaction.h"
#include "database/repositories/PersonRepository.h"
#include "database/repositories/ReferenceRepository.h"
#include "database/repositories/WorkRepository.h"
#include <QCollator>
#include <QLocale>
#include <QCoreApplication>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QXmlStreamReader>
#include <QImageReader>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QNetworkAccessManager>
#include <QNetworkReply>
#include <QNetworkRequest>
#include <QEventLoop>
#include <QTimer>
#include <QUrl>
#include <QSet>
#include <QHash>
#include <QSaveFile>
#include <QScopeGuard>
#include <QRegularExpression>
#include <algorithm>
#include <utility>

namespace darkeye::nfo
{

namespace
{
// Preserve ElementTree's direct-child lookup and text before the first child.
struct Element final
{
    QString name, text, preview, defaultId, idType;
    QList<Element> children;

    const Element *first(const QString &tag) const
    {
        for (const auto &child : children) if (child.name == tag) return &child;
        return nullptr;
    }
    QString value(const QString &tag) const
    {
        const auto *child = first(tag);
        return child ? child->text.trimmed() : QString{};
    }
};

Element readElement(QXmlStreamReader &xml)
{
    Element result;
    result.name = xml.namespaceUri().isEmpty() ? xml.name().toString()
        : QStringLiteral("{%1}%2").arg(xml.namespaceUri().toString(), xml.name().toString());
    result.preview = xml.attributes().value(QStringLiteral("preview")).toString().trimmed();
    result.defaultId = xml.attributes().value(QStringLiteral("default")).toString().trimmed();
    if (result.name == QStringLiteral("uniqueid"))
        result.idType = xml.attributes().value(QStringLiteral("type")).toString().trimmed();
    bool beforeChild = true;
    while (!xml.atEnd()) {
        xml.readNext();
        if (xml.isEndElement()) break;
        if (xml.isStartElement()) {
            beforeChild = false;
            result.children.append(readElement(xml));
        } else if (xml.isCharacters() && beforeChild) result.text += xml.text();
    }
    return result;
}

QString imageValue(const Element &node)
{
    const QString text = node.text.trimmed();
    return text.isEmpty() ? node.preview : text;
}
} // namespace

std::optional<ParsedNfo> parseNfo(const QString &path, bool mdcz, QString *error)
{
    QFile file(path);
    if (!file.open(QIODevice::ReadOnly | QIODevice::Text)) {
        *error = QCoreApplication::translate("Darkeye", "无法读取文件：%1").arg(file.errorString());
        return std::nullopt;
    }
    QXmlStreamReader xml(&file);
    Element root;
    if (xml.readNextStartElement()) root = readElement(xml);
    // Consume the whole document to reject malformed XML after </movie> too.
    while (!xml.atEnd()) xml.readNext();
    if (xml.hasError()) {
        *error = QCoreApplication::translate("Darkeye", "XML 解析失败：%1").arg(xml.errorString());
        return std::nullopt;
    }
    if (root.name != QStringLiteral("movie")) {
        *error = QCoreApplication::translate("Darkeye", "根元素必须是 <movie>");
        return std::nullopt;
    }
    ParsedNfo result;
    result.serial = root.value(QStringLiteral("id"));
    if (result.serial.isEmpty()) result.serial = root.value(QStringLiteral("num"));
    if (result.serial.isEmpty()) {
        QString fallback;
        for (const auto &node : root.children) {
            if (node.name != QStringLiteral("uniqueid")) continue;
            if (!mdcz && node.idType != QStringLiteral("darkeye")) continue;
            const QString value = node.text.trimmed();
            if (value.isEmpty()) continue;
            if (fallback.isEmpty()) fallback = value;
            if (node.defaultId.compare(QStringLiteral("true"), Qt::CaseInsensitive) == 0) {
                result.serial = value;
                break;
            }
        }
        if (result.serial.isEmpty()) result.serial = fallback;
    }
    if (result.serial.isEmpty()) {
        *error = mdcz ? QCoreApplication::translate("Darkeye", "NFO 中缺少番号（<id>/<num>/<uniqueid>）")
                      : QCoreApplication::translate("Darkeye", "NFO 中缺少番号（<id> 或 <num>）");
        return std::nullopt;
    }
    result.serial = result.serial.toUpper();
    // The serial is also used as a filename on every supported platform.
    static const QRegularExpression invalidFilename(
        QStringLiteral(R"re([<>:"/\\|?*\x00-\x1f]|^(?:CON|PRN|AUX|NUL|COM[1-9¹²³]|LPT[1-9¹²³]) *(?:\.|$)|^\.\.?$)re"));
    if (result.serial.contains(invalidFilename)) {
        *error = QCoreApplication::translate("Darkeye", "番号不能用作文件名");
        return std::nullopt;
    }
    result.title = root.value(QStringLiteral("title"));
    result.plot = root.value(QStringLiteral("plot"));
    result.director = root.value(QStringLiteral("director"));
    result.notes = root.value(QStringLiteral("source"));
    result.studio = root.value(QStringLiteral("studio"));
    result.releaseDate = root.value(QStringLiteral("premiered"));
    if (mdcz && result.releaseDate.isEmpty()) result.releaseDate = root.value(QStringLiteral("releasedate"));
    if (result.releaseDate.isEmpty()) result.releaseDate = root.value(QStringLiteral("release"));
    bool ok = false;
    const int runtime = root.value(QStringLiteral("runtime")).toInt(&ok);
    if (ok) result.runtime = runtime;
    QSet<QString> actorNames;
    for (const auto &node : root.children) {
        if (node.name == QStringLiteral("actor")) {
            const QString name = node.value(QStringLiteral("name"));
            if (!name.isEmpty() && (!mdcz || !actorNames.contains(name))) {
                result.cast.append({name, node.value(QStringLiteral("thumb"))});
                actorNames.insert(name);
            }
        } else if (node.name == QStringLiteral("genre") || node.name == QStringLiteral("tag")) {
            const QString value = node.text.trimmed();
            auto &names = node.name == QStringLiteral("genre") ? result.genres : result.tags;
            if (!value.isEmpty() && (!mdcz || !names.contains(value))) names.append(value);
        } else if (node.name == QStringLiteral("thumb")) {
            const QString value = imageValue(node);
            if (!value.isEmpty()) result.coverCandidates.append(value);
        }
    }
    if (const auto *set = root.first(QStringLiteral("set"))) {
        result.series = set->value(QStringLiteral("name"));
        if (result.series.isEmpty()) result.series = set->text.trimmed();
    }
    if (!mdcz && result.series.isEmpty()) result.series = result.tags.value(0);
    if (mdcz) {
        const auto *metadata = root.first(QStringLiteral("mdcz"));
        const auto *scene = metadata ? metadata->first(QStringLiteral("scene_images")) : nullptr;
        if (scene) for (const auto &image : scene->children) {
            if (image.name == QStringLiteral("image") && !image.text.trimmed().isEmpty())
                result.fanart.append({image.text.trimmed(), {}});
        }
    } else if (const auto *fanart = root.first(QStringLiteral("fanart"))) {
        for (const auto &thumb : fanart->children) {
            if (thumb.name != QStringLiteral("thumb")) continue;
            const QString value = imageValue(thumb);
            if (!value.isEmpty()) result.fanart.append({value, {}});
        }
    }
    return result;
}

bool isRemoteImage(const QString &source) { const QUrl url(source); return url.isValid() && (url.scheme() == QStringLiteral("http") || url.scheme() == QStringLiteral("https")); }
bool isBlockedImage(const QString &source)
{
    const QString lower = source.trimmed().toLower();
    return lower.startsWith(QStringLiteral("https://www.javsee.in"))
        || lower.startsWith(QStringLiteral("http://www.javsee.in"));
}
QImage downloadImage(const QString &source)
{
    if (isBlockedImage(source)) return {};
    QNetworkAccessManager manager; QNetworkReply *reply = manager.get(QNetworkRequest(QUrl(source))); QEventLoop loop; QTimer timeout; timeout.setSingleShot(true);
    QObject::connect(reply, &QNetworkReply::finished, &loop, &QEventLoop::quit); QObject::connect(&timeout, &QTimer::timeout, reply, &QNetworkReply::abort); timeout.start(30000); loop.exec();
    const QByteArray body = reply->readAll(); const bool ok = reply->error() == QNetworkReply::NoError; reply->deleteLater();
    return ok ? QImage::fromData(body) : QImage{};
}
QString resolveLocalImage(const QString &source)
{
    if (isRemoteImage(source)) return {}; if (QFileInfo(source).isFile()) return QFileInfo(source).absoluteFilePath();
    return {};
}
QString pickCover(const ParsedNfo &nfo)
{
    QStringList large, neutral, small, remote;
    for (const QString &candidate : nfo.coverCandidates) { if (isRemoteImage(candidate)) { remote.append(candidate); continue; } const QString local = resolveLocalImage(candidate); if (local.isEmpty()) continue; const QString lower = local.toLower().replace(u'\\', u'/'); if (lower.contains(QStringLiteral("bigpic")) || lower.contains(QStringLiteral("largepic")) || lower.contains(QStringLiteral("/large/"))) large.append(local); else if (lower.contains(QStringLiteral("smallpic")) || lower.contains(QStringLiteral("small_pic")) || lower.contains(QStringLiteral("/small/"))) small.append(local); else neutral.append(local); }
    if (!large.isEmpty()) { std::sort(large.begin(), large.end(), [](const QString &left, const QString &right) { return (left.contains(QStringLiteral("bigpic"), Qt::CaseInsensitive) ? 0 : 1) < (right.contains(QStringLiteral("bigpic"), Qt::CaseInsensitive) ? 0 : 1); }); return large.first(); }
    if (!neutral.isEmpty()) return neutral.first(); if (!small.isEmpty()) return small.first(); if (!remote.isEmpty()) return remote.first(); for (const auto &cast : nfo.cast) if (!cast.thumb.isEmpty()) return cast.thumb; return {};
}
QSet<QString> maleActorNames(const settings::Paths &paths)
{
    QFile file(QDir(paths.configDirectory()).filePath(QStringLiteral("actors_cn_jp_export.json"))); if (!file.open(QIODevice::ReadOnly)) return {};
    QSet<QString> names; for (const QJsonValue &value : QJsonDocument::fromJson(file.readAll()).array()) if (!value.toString().trimmed().isEmpty()) names.insert(value.toString().trimmed()); return names;
}
QString fanartJson(const QList<ParsedNfo::Fanart> &items) { QJsonArray array; for (const auto &item : items) if (!item.url.isEmpty() || !item.file.isEmpty()) array.append(QJsonObject{{QStringLiteral("url"), item.url}, {QStringLiteral("file"), item.file}}); return array.isEmpty() ? QString{} : QString::fromUtf8(QJsonDocument(array).toJson(QJsonDocument::Compact)); }

namespace
{
QString safeFanartStem(QString stem)
{
    static const QRegularExpression forbidden(QStringLiteral("[<>:\"/\\\\|?*\\x00-\\x1f]"));
    stem.replace(forbidden, QStringLiteral("_"));
    while (stem.startsWith(u' ') || stem.startsWith(u'.')) stem.remove(0, 1);
    while (stem.endsWith(u' ') || stem.endsWith(u'.')) stem.chop(1);
    return stem.isEmpty() ? QStringLiteral("fanart") : stem;
}

QList<ParsedNfo::Fanart> migrateMdczFanart(const QList<ParsedNfo::Fanart> &scenes,
                                         const QString &path, const settings::Paths &paths,
                                         const QString &serial, const QSet<QString> &existingUrls,
                                         QStringList &sourceFiles,
                                         QStringList &createdFiles)
{
    struct Pair { QString url, source; };
    QList<Pair> pairs;
    QStringList unresolved;
    QList<ParsedNfo::Fanart> remote;
    QSet<QString> seenUrls, usedSources;
    const QDir sourceDir(QDir(QFileInfo(path).absolutePath()).filePath(QStringLiteral("extrafanart")));
    for (const auto &scene : scenes)
    {
        if (seenUrls.contains(scene.url))
            continue;
        seenUrls.insert(scene.url);
        const QString basename = QFileInfo(QUrl(scene.url).path(QUrl::FullyDecoded)).fileName();
        const QString name = basename.isEmpty() || basename == QStringLiteral(".") || basename == QStringLiteral("..")
            ? QString{} : safeFanartStem(QFileInfo(basename).completeBaseName()) + QStringLiteral(".jpg");
        const QFileInfo source(sourceDir.filePath(name));
        const QString sourcePath = source.absoluteFilePath();
        if (!name.isEmpty() && source.isFile() && !usedSources.contains(sourcePath))
        {
            pairs.append({scene.url, sourcePath});
            usedSources.insert(sourcePath);
        }
        else
        {
            unresolved.append(scene.url);
        }
    }
    QFileInfoList freeFiles;
    const QSet<QString> extensions{QStringLiteral("jpg"), QStringLiteral("jpeg"), QStringLiteral("png"), QStringLiteral("webp")};
    for (const auto &file : sourceDir.entryInfoList(QDir::Files, QDir::NoSort))
        if (extensions.contains(file.suffix().toLower()) && !usedSources.contains(file.absoluteFilePath()))
            freeFiles.append(file);
    QCollator fileOrder{QLocale(QLocale::English)};
    fileOrder.setNumericMode(true);
    fileOrder.setCaseSensitivity(Qt::CaseInsensitive);
    std::sort(freeFiles.begin(), freeFiles.end(), [&fileOrder](const QFileInfo &a, const QFileInfo &b) {
        const int order = fileOrder.compare(a.fileName(), b.fileName());
        return order == 0 ? a.fileName() < b.fileName() : order < 0;
    });
    for (qsizetype index = 0; index < unresolved.size(); ++index)
    {
        const QString &url = unresolved.at(index);
        if (index < freeFiles.size())
            pairs.append({url, freeFiles.at(index).absoluteFilePath()});
        else
            remote.append({url, {}});
    }
    // Python puts migrated entries first, followed by unresolved remote entries.
    QList<ParsedNfo::Fanart> migrated;
    for (const auto &pair : pairs) {
        if (existingUrls.contains(pair.url))
            continue;
        const QString file = fanart::storeImage(paths.fanartDirectory(), serial, migrated.size() + 1,
                                                pair.source, nullptr);
        migrated.append({pair.url, file});
        if (!file.isEmpty())
        {
            sourceFiles.append(pair.source);
            createdFiles.append(QDir(paths.fanartDirectory()).filePath(file));
        }
    }
    for (const auto &scene : remote) {
        if (!existingUrls.contains(scene.url))
            migrated.append(scene);
    }
    return migrated;
}
} // namespace

QString fieldLabel(Field field)
{
    switch (field) {
    case Field::Title: return QCoreApplication::translate("Darkeye", "日文标题");
    case Field::Plot: return QCoreApplication::translate("Darkeye", "日文剧情");
    case Field::Director: return QCoreApplication::translate("Darkeye", "导演");
    case Field::Date: return QCoreApplication::translate("Darkeye", "发行日期");
    case Field::Notes: return QCoreApplication::translate("Darkeye", "备注");
    case Field::Runtime: return QCoreApplication::translate("Darkeye", "时长");
    case Field::Maker: return QCoreApplication::translate("Darkeye", "厂商");
    case Field::Label: return QCoreApplication::translate("Darkeye", "发行商");
    case Field::Series: return QCoreApplication::translate("Darkeye", "系列");
    case Field::Cast: return QCoreApplication::translate("Darkeye", "演职员");
    case Field::Tags: return QCoreApplication::translate("Darkeye", "标签");
    case Field::Cover: return QCoreApplication::translate("Darkeye", "封面");
    case Field::Fanart: return QCoreApplication::translate("Darkeye", "剧照");
    }
    return {};
}

namespace
{
using TagIds = QHash<QString, qint64>;

TagIds loadTagIds(const ReferenceRepository &references, QString *error)
{
    TagIds ids;
    for (const auto &tag : references.listTags(error)) {
        for (const auto &name : QStringList{tag.name} + tag.aliases) {
            if (!ids.contains(name))
                ids.insert(name, tag.id);
        }
    }
    return ids;
}

QString coverSource(const ParsedNfo &parsed, const QString &path, bool mdcz)
{
    QString cover;
    if (mdcz)
        cover = resolveLocalImage(QFileInfo(path).dir().filePath(QStringLiteral("fanart.jpg")));
    if (cover.isEmpty())
        cover = pickCover(parsed);
    if (isBlockedImage(cover))
        return {};
    return isRemoteImage(cover) ? cover : resolveLocalImage(cover);
}

struct ImportValues final
{
    WorkDetails local;
    QStringList cast, tags;
    QList<ParsedNfo::Fanart> fanart;
    QJsonArray localFanart;
    QSet<QString> localFanartUrls;
};

ImportValues inspect(QSqlDatabase database, const TagIds &tagIds, ImportEntry &entry,
                     bool mdcz, ImportMode mode, QString *error)
{
    ImportValues values;
    const ParsedNfo &parsed = *entry.parsed;
    const WorkRepository works(database);
    const auto id = works.findIdBySerial(parsed.serial, error);
    if (!error->isEmpty())
        return values;
    entry.status = id ? Status::Existing : Status::New;
    if (id) {
        const auto local = works.findDetailsById(*id, error);
        if (!local || !error->isEmpty()) {
            if (error->isEmpty())
                *error = QCoreApplication::translate("Darkeye", "无法读取本地作品：%1").arg(parsed.serial);
            return values;
        }
        values.local = *local;
        entry.workId = *id;
        if (local->work.deleted) {
            entry.status = Status::Conflict;
            entry.message = QCoreApplication::translate("Darkeye", "作品已在回收站，已跳过。");
            return values;
        }
    }

    const Work &work = values.local.work;
    const bool merge = mode == ImportMode::Merge;
    const bool canUpdate = mode != ImportMode::Preview && (!id || mode != ImportMode::AddOnly);
    const auto compare = [&](Field field, const QString &local, const QString &incoming,
                             bool missing, bool replace, bool conflict) {
        if (incoming.isEmpty())
            return;
        const bool apply = canUpdate && (missing || (merge && replace));
        entry.differences.append({field, local, incoming, apply, conflict});
        if (id && conflict)
            entry.status = Status::Conflict;
    };
    const auto text = [&](Field field, const QString &current, const QString &incoming) {
        const bool missing = current.trimmed().isEmpty()
            || (field == Field::Director && current.trimmed() == QStringLiteral("----"));
        if (current.trimmed() != incoming)
            compare(field, current, incoming, missing, true, !missing);
    };
    text(Field::Title, work.japaneseTitle, parsed.title);
    text(Field::Plot, work.japaneseStory, parsed.plot);
    text(Field::Director, work.director, parsed.director);
    text(Field::Date, work.releaseDate, parsed.releaseDate);
    text(Field::Notes, work.notes, parsed.notes);
    if (parsed.runtime && work.runtime != parsed.runtime)
        compare(Field::Runtime, work.runtime ? QString::number(*work.runtime) : QString{},
                QString::number(*parsed.runtime), !work.runtime, true, work.runtime.has_value());

    const ReferenceRepository references(database);
    const QStringList studio = parsed.studio.split(u'/', Qt::SkipEmptyParts);
    const auto reference = [&](Field field, ReferenceKind kind, std::optional<qint64> current,
                               const QString &name, const QString &incoming) {
        if (incoming.isEmpty() || !error->isEmpty())
            return;
        if (current && references.findByName(kind, incoming, error) == current)
            return;
        compare(field, name, incoming, !current, true, current.has_value());
    };
    reference(Field::Maker, ReferenceKind::Maker, work.makerId, values.local.makerName, studio.value(0).trimmed());
    reference(Field::Label, ReferenceKind::Label, work.labelId, values.local.labelName, studio.value(1).trimmed());
    reference(Field::Series, ReferenceKind::Series, work.seriesId, values.local.seriesName, parsed.series);
    if (!error->isEmpty())
        return values;

    const PersonRepository people(database);
    const auto hasId = [](const auto &items, std::optional<qint64> personId) {
        return personId && std::any_of(items.cbegin(), items.cend(), [personId](const auto &item) {
            return item.id == *personId;
        });
    };
    QStringList localCast;
    for (const auto &person : values.local.actresses) localCast.append(person.name);
    for (const auto &person : values.local.actors) localCast.append(person.name);
    for (const auto &cast : parsed.cast) {
        if (id) {
            const auto actress = people.findByName(PersonKind::Actress, cast.name, error);
            if (!error->isEmpty()) return values;
            const auto actor = actress ? std::nullopt : people.findByName(PersonKind::Actor, cast.name, error);
            if (!error->isEmpty()) return values;
            if (hasId(values.local.actresses, actress) || hasId(values.local.actors, actor))
                continue;
        }
        if (!values.cast.contains(cast.name))
            values.cast.append(cast.name);
    }
    compare(Field::Cast, localCast.join(u'\n'), values.cast.join(u'\n'), localCast.isEmpty(), true, false);

    QStringList localTags;
    for (const auto &tag : values.local.tags) localTags.append(tag.name);
    const QStringList names = mdcz ? parsed.genres + parsed.tags : parsed.genres;
    for (const auto &name : names) {
        const auto tagId = tagIds.constFind(name);
        if (tagId == tagIds.cend() || !hasId(values.local.tags, *tagId))
            values.tags.append(name);
    }
    values.tags.removeDuplicates();
    compare(Field::Tags, localTags.join(u'\n'), values.tags.join(u'\n'), localTags.isEmpty(), true, false);

    const QString cover = coverSource(parsed, entry.path, mdcz);
    if (cover != work.imageUrl && (work.imageUrl.trimmed().isEmpty()
                                  || !values.local.coverSourceUrls.contains(cover)))
        compare(Field::Cover, work.imageUrl, cover, work.imageUrl.trimmed().isEmpty(), false, false);

    values.localFanart = QJsonDocument::fromJson(work.fanartJson.toUtf8()).array();
    QStringList localScenes, newScenes;
    for (const auto &scene : values.localFanart) {
        const auto item = scene.toObject();
        const QString url = item.value(QStringLiteral("url")).toString();
        const QString file = item.value(QStringLiteral("file")).toString();
        localScenes.append(url.isEmpty() ? file : url);
        values.localFanartUrls.insert(url);
    }
    auto seenScenes = values.localFanartUrls;
    for (const auto &scene : parsed.fanart) {
        if (seenScenes.contains(scene.url))
            continue;
        seenScenes.insert(scene.url);
        newScenes.append(scene.url);
        values.fanart.append(scene);
    }
    compare(Field::Fanart, localScenes.join(u'\n'), newScenes.join(u'\n'), localScenes.isEmpty(), true, false);
    entry.actionable = mode != ImportMode::Preview && (!id ||
        std::any_of(entry.differences.cbegin(), entry.differences.cend(), [](const Difference &change) {
            return change.apply;
        }));
    return values;
}
} // namespace

QList<ImportEntry> preflight(QSqlDatabase database, const QStringList &files, bool mdcz,
                             ImportMode mode, QString *error, const ScanCancelled &cancelled)
{
    error->clear();
    QList<ImportEntry> entries;
    QHash<QString, QList<qsizetype>> bySerial;
    QSet<QString> paths;
    for (const QString &file : files) {
        if (cancelled && cancelled())
            return {};
        const QString canonical = QFileInfo(file).canonicalFilePath();
        if (!canonical.isEmpty() && paths.contains(canonical))
            continue;
        if (!canonical.isEmpty())
            paths.insert(canonical);
        ImportEntry entry;
        entry.path = file;
        entry.parsed = parseNfo(file, mdcz, &entry.message);
        if (entry.parsed)
            bySerial[entry.parsed->serial].append(entries.size());
        entries.append(std::move(entry));
    }
    Transaction snapshot(database);
    if (!snapshot.isActive(error))
        return {};
    const TagIds tags = loadTagIds(ReferenceRepository(database), error);
    if (!error->isEmpty())
        return {};

    QHash<QString, QString> duplicateMessages;
    for (auto &entry : entries) {
        if (!entry.parsed)
            continue;
        if (cancelled && cancelled())
            return {};
        const auto &group = bySerial[entry.parsed->serial];
        if (group.size() > 1) {
            const QString &serial = entry.parsed->serial;
            if (!duplicateMessages.contains(serial)) {
                QStringList sources;
                for (qsizetype index : group)
                    sources.append(entries.at(index).path);
                duplicateMessages.insert(serial,
                    QCoreApplication::translate("Darkeye", "多份 NFO 使用同一番号，已跳过：\n%1")
                        .arg(sources.join(u'\n')));
            }
            entry.status = Status::Conflict;
            entry.message = duplicateMessages.value(serial);
            continue;
        }
        inspect(database, tags, entry, mdcz, mode, error);
        if (!error->isEmpty())
            return {};
    }
    if (!snapshot.commit(error))
        return {};
    return entries;
}

namespace
{
bool writeEntry(QSqlDatabase database, const ImportEntry &entry, bool mdcz, ImportMode mode,
                const settings::Paths &paths, QString *message, bool legacy = false)
{
    message->clear();
    if (!entry.actionable || !entry.parsed || mode == ImportMode::Preview)
        return false;
    const auto &parsed = *entry.parsed;
    const auto plannedCover = std::find_if(entry.differences.cbegin(), entry.differences.cend(),
        [](const Difference &change) { return change.field == Field::Cover && change.apply; });
    QImage image;
    QString coverWarning;
    if (plannedCover != entry.differences.cend()) {
        const QString &source = plannedCover->incoming;
        image = isRemoteImage(source) ? downloadImage(source) : QImageReader(source).read();
        if (image.isNull())
            coverWarning = QCoreApplication::translate("Darkeye", "无法读取封面：%1").arg(source);
    }

    Transaction transaction(database, Transaction::Mode::Immediate);
    if (!transaction.isActive(message))
        return false;
    WorkRepository works(database);
    ReferenceRepository references(database);
    PersonRepository people(database);
    auto tags = loadTagIds(references, message);
    if (!message->isEmpty())
        return false;
    ImportEntry current;
    current.path = entry.path;
    current.parsed = parsed;
    auto values = inspect(database, tags, current, mdcz, mode, message);
    if (!message->isEmpty())
        return false;
    if (current.workId != entry.workId || current.status != entry.status
        || current.differences != entry.differences || !current.actionable) {
        *message = QCoreApplication::translate("Darkeye", "预检结果已变化，请重新预检：%1").arg(parsed.serial);
        return false;
    }

    Work work = values.local.work;
    work.serialNumber = parsed.serial;
    if (!work.id)
        work.director = QStringLiteral("----");
    QList<qint64> actressIds, actorIds, tagIds;
    QString coverFile;
    QStringList sourceFanartFiles, createdFanartFiles;
    bool changedFanart = false;
    auto cleanup = qScopeGuard([&] {
        if (!coverFile.isEmpty())
            QFile::remove(coverFile);
        for (const auto &file : createdFanartFiles)
            QFile::remove(file);
    });
    const auto resolve = [&](ReferenceKind kind, const QString &name, std::optional<qint64> &id) {
        id = references.findByName(kind, name, message);
        if (!id && message->isEmpty())
            id = references.create({.kind = kind, .chineseName = name, .japaneseName = name}, message);
        return id.has_value();
    };

    for (const auto &change : current.differences) {
        if (!change.apply)
            continue;
        const auto &incoming = change.incoming;
        switch (change.field) {
        case Field::Title: work.japaneseTitle = incoming; break;
        case Field::Plot: work.japaneseStory = incoming; break;
        case Field::Director: work.director = incoming; break;
        case Field::Date: work.releaseDate = incoming; break;
        case Field::Notes: work.notes = incoming; break;
        case Field::Runtime: work.runtime = parsed.runtime; break;
        case Field::Maker:
            if (!resolve(ReferenceKind::Maker, incoming, work.makerId)) return false;
            break;
        case Field::Label:
            if (!resolve(ReferenceKind::Label, incoming, work.labelId)) return false;
            break;
        case Field::Series:
            if (!resolve(ReferenceKind::Series, incoming, work.seriesId)) return false;
            break;
        case Field::Cast: {
            const QSet<QString> maleNames = mdcz ? QSet<QString>{} : maleActorNames(paths);
            for (const auto &name : std::as_const(values.cast)) {
                auto kind = PersonKind::Actress;
                auto id = people.findByName(kind, name, message);
                if (!id && message->isEmpty()) {
                    kind = PersonKind::Actor;
                    id = people.findByName(kind, name, message);
                }
                if (!id && message->isEmpty()) {
                    kind = !mdcz && maleNames.contains(name) ? PersonKind::Actor : PersonKind::Actress;
                    id = people.create(kind, name, name, message);
                    if (mdcz && !id) {
                        message->clear();
                        kind = PersonKind::Actor;
                        id = people.create(kind, name, name, message);
                    }
                }
                if (!id)
                    return false;
                auto &ids = kind == PersonKind::Actress ? actressIds : actorIds;
                if (!ids.contains(*id))
                    ids.append(*id);
            }
            break;
        }
        case Field::Tags:
            for (const auto &name : std::as_const(values.tags)) {
                if (!tags.contains(name)) {
                    const auto id = references.createTag({.name = name, .typeId = 11}, message);
                    if (!id)
                        return false;
                    tags.insert(name, *id);
                }
                const qint64 id = tags.value(name);
                if (!tagIds.contains(id))
                    tagIds.append(id);
            }
            break;
        case Field::Cover: {
            if (image.isNull())
                break;
            const QDir directory(paths.workCoverDirectory());
            const QString prefix = directory.filePath(parsed.serial);
            QString target = prefix + QStringLiteral(".jpg");
            for (int index = 1; QFileInfo(target).exists() || QFileInfo(target).isSymLink(); ++index)
                target = prefix + QStringLiteral("-nfo-%1.jpg").arg(index);
            QSaveFile output(target);
            if (!QDir().mkpath(directory.absolutePath()) || !output.open(QIODevice::WriteOnly)
                || !image.save(&output, "JPEG", 90) || !output.commit()) {
                coverWarning = QCoreApplication::translate("Darkeye", "无法保存封面：%1").arg(target);
                break;
            }
            coverFile = target;
            work.imageUrl = QFileInfo(target).fileName();
            break;
        }
        case Field::Fanart: {
            if (mdcz)
                values.fanart = migrateMdczFanart(parsed.fanart, entry.path, paths, work.serialNumber,
                                                 values.localFanartUrls, sourceFanartFiles, createdFanartFiles);
            const auto additions = QJsonDocument::fromJson(fanartJson(values.fanart).toUtf8()).array();
            for (const auto &scene : additions)
                values.localFanart.append(scene);
            work.fanartJson = QString::fromUtf8(QJsonDocument(values.localFanart).toJson(QJsonDocument::Compact));
            changedFanart = true;
            break;
        }
        }
    }
    if (work.id && !coverWarning.isEmpty()
        && std::none_of(current.differences.cbegin(), current.differences.cend(),
            [](const Difference &change) { return change.apply && change.field != Field::Cover; })) {
        *message = coverWarning;
        return false;
    }
    const bool saved = work.id
        ? works.supplementDetails(work, actressIds, actorIds, tagIds, changedFanart, message)
        : works.insertComplete(work, actressIds, actorIds, tagIds, message).has_value();
    if (!saved || !transaction.commit(message))
        return false;
    cleanup.dismiss();
    if (!coverFile.isEmpty())
        prepareSpineThumbnail(coverFile);
    if (legacy) {
        for (const auto &source : std::as_const(sourceFanartFiles))
            QFile::remove(source);
    }
    *message = legacy ? QCoreApplication::translate("Darkeye", "已从 NFO 导入作品：%1").arg(parsed.serial)
                      : coverWarning;
    return true;
}
} // namespace

bool applyEntry(QSqlDatabase database, const ImportEntry &entry, bool mdcz, ImportMode mode,
                const settings::Paths &paths, QString *message)
{
    return writeEntry(database, entry, mdcz, mode, paths, message);
}

bool importNfo(QSqlDatabase database, const QString &path, bool mdcz,
               const settings::Paths &paths, QString *message, bool *alreadyInLibrary)
{
    if (alreadyInLibrary)
        *alreadyInLibrary = false;
    const auto entries = preflight(database, {path}, mdcz, ImportMode::AddOnly, message);
    if (entries.isEmpty())
        return false;
    const auto &entry = entries.first();
    if (entry.workId) {
        if (alreadyInLibrary)
            *alreadyInLibrary = true;
        *message = QCoreApplication::translate("Darkeye", "番号「%1」已在库中，已跳过导入。").arg(entry.parsed->serial);
        return false;
    }
    if (!entry.actionable) {
        *message = entry.message;
        return false;
    }
    return writeEntry(database, entry, mdcz, ImportMode::AddOnly, paths, message, true);
}

} // namespace darkeye::nfo
