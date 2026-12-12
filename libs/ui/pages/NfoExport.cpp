#include "ui/pages/NfoExport.h"
#include "database/repositories/WorkRepository.h"
#include "settings/Settings.h"
#include <QComboBox>
#include <QCoreApplication>
#include <QDialogButtonBox>
#include <QFileDialog>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QLineEdit>
#include <QListWidget>
#include <QMessageBox>
#include <QProgressDialog>
#include <QPushButton>
#include <QRegularExpression>
#include <QTemporaryFile>
#include <QVBoxLayout>
#include <QXmlStreamWriter>

namespace darkeye::nfo
{
bool exportWork(const WorkDetails &details, ExportFormat format, const settings::Paths &paths,
                const QString &destination, const QString &locale, QString *error)
{
    QTemporaryFile file(QFileInfo(destination).dir().filePath(".darkeye-XXXXXX"));
    if (!file.open()) {
        *error = file.errorString();
        return false;
    }
    QXmlStreamWriter xml(&file);
    xml.setAutoFormatting(true);
    xml.writeStartDocument();
    xml.writeStartElement("movie");
    const auto field = [&](const QString &name, const QString &value) {
        if (!value.trimmed().isEmpty()) xml.writeTextElement(name, value);
    };
    const Work &work = details.work;
    const QString title = work.titleForLocale(locale);
    field("title", title.isEmpty() ? work.serialNumber : title);
    field("originaltitle", work.japaneseTitle);
    field("plot", work.storyForLocale(locale));
    xml.writeStartElement("uniqueid");
    xml.writeAttribute("type", "darkeye");
    xml.writeAttribute("default", "true");
    xml.writeCharacters(work.serialNumber);
    xml.writeEndElement();
    if (format != ExportFormat::MediaServer)
        field("id", work.serialNumber);
    if (format == ExportFormat::Jvedio || format == ExportFormat::Mdcz) {
        field("num", work.serialNumber);
        field("source", work.notes);
    }
    field("premiered", work.releaseDate);
    field("year", work.releaseDate.left(4));
    if (format == ExportFormat::Mdcz || format == ExportFormat::MediaServer)
        field("releasedate", work.releaseDate);
    if (work.runtime) field("runtime", QString::number(*work.runtime));
    if (work.director != "----") field("director", work.director);
    field("studio", details.makerName);
    if (!details.seriesName.isEmpty()) {
        if (format == ExportFormat::MediaServer) field("set", details.seriesName);
        else {
            xml.writeStartElement("set");
            field("name", details.seriesName);
            xml.writeEndElement();
        }
    }
    for (const auto &person : details.actresses + details.actors) {
        xml.writeStartElement("actor");
        field("name", person.name);
        xml.writeEndElement();
    }
    for (const auto &tag : details.tags) field("genre", tag.name);
    QStringList covers = details.coverSourceUrls;
    if (!work.imageUrl.isEmpty()) {
        const QString local = QDir(paths.workCoverDirectory()).absoluteFilePath(work.imageUrl);
        if (QFileInfo(local).isFile()) covers.prepend(local);
    }
    for (const auto &cover : covers) {
        xml.writeStartElement("thumb");
        xml.writeAttribute("aspect", "poster");
        xml.writeCharacters(cover);
        xml.writeEndElement();
    }
    QStringList scenes;
    for (const auto &item : QJsonDocument::fromJson(work.fanartJson.toUtf8()).array()) {
        const auto scene = item.toObject();
        QString source = scene.value("url").toString();
        const QString local = QDir(paths.fanartDirectory()).absoluteFilePath(scene.value("file").toString());
        if (source.isEmpty() && QFileInfo(local).isFile()) source = local;
        if (!source.isEmpty()) scenes.append(source);
    }
    if (!scenes.isEmpty()) {
        xml.writeStartElement("fanart");
        for (const auto &scene : scenes) field("thumb", scene);
        xml.writeEndElement();
        if (format == ExportFormat::Mdcz) {
            xml.writeStartElement("mdcz");
            xml.writeStartElement("scene_images");
            for (const auto &scene : scenes) field("image", scene);
            xml.writeEndElement();
            xml.writeEndElement();
        }
    }
    xml.writeEndDocument();
    if (xml.hasError() || !file.flush() || !file.rename(destination)) {
        *error = xml.hasError() ? QCoreApplication::translate("Darkeye", "写入 NFO XML 失败") : file.errorString();
        return false;
    }
    file.setAutoRemove(false);
    return true;
}

void chooseWorksToExport(QWidget *parent, QSqlDatabase database, const settings::Paths &paths)
{
    WorkRepository repository(database);
    WorkSearch search;
    search.limit = 0;
    search.order = WorkSortOrder::SerialAscending;
    QString error;
    const auto works = repository.search(search, &error);
    const QString heading = QCoreApplication::translate("Darkeye", "选择作品导出 NFO");
    if (works.isEmpty()) {
        QMessageBox::information(parent, heading, error.isEmpty() ? QCoreApplication::translate("Darkeye", "没有可导出的作品") : error);
        return;
    }
    QDialog dialog(parent);
    dialog.setWindowTitle(heading);
    dialog.resize(560, 520);
    QVBoxLayout layout(&dialog);
    QComboBox formats;
    formats.addItem("Kodi", int(ExportFormat::Kodi));
    formats.addItem("Jellyfin / Emby", int(ExportFormat::MediaServer));
    formats.addItem("Jvedio", int(ExportFormat::Jvedio));
    formats.addItem("MDCZ", int(ExportFormat::Mdcz));
    layout.addWidget(&formats);
    QLineEdit filter;
    filter.setPlaceholderText(QCoreApplication::translate("Darkeye", "搜索番号或标题"));
    layout.addWidget(&filter);
    QListWidget list;
    layout.addWidget(&list);
    const QString locale = settings::activeInterfaceLocale();
    for (const auto &work : works) {
        auto *item = new QListWidgetItem(work.serialNumber + "  " + work.titleForLocale(locale), &list);
        item->setData(Qt::UserRole, work.id);
        item->setCheckState(Qt::Unchecked);
    }
    QObject::connect(&filter, &QLineEdit::textChanged, &dialog, [&](const QString &text) {
        for (int i = 0; i < list.count(); ++i)
            list.item(i)->setHidden(!list.item(i)->text().contains(text, Qt::CaseInsensitive));
    });
    QDialogButtonBox buttons(QDialogButtonBox::Ok | QDialogButtonBox::Cancel);
    auto *select = buttons.addButton(QCoreApplication::translate("Darkeye", "勾选当前结果"), QDialogButtonBox::ActionRole);
    QObject::connect(select, &QPushButton::clicked, &dialog, [&] {
        for (int i = 0; i < list.count(); ++i)
            if (!list.item(i)->isHidden()) list.item(i)->setCheckState(Qt::Checked);
    });
    layout.addWidget(&buttons);
    QList<qint64> ids;
    QObject::connect(&buttons, &QDialogButtonBox::accepted, &dialog, [&] {
        for (int i = 0; i < list.count(); ++i)
            if (list.item(i)->checkState() == Qt::Checked) ids.append(list.item(i)->data(Qt::UserRole).toLongLong());
        if (ids.isEmpty()) QMessageBox::information(&dialog, heading, QCoreApplication::translate("Darkeye", "请先勾选作品"));
        else dialog.accept();
    });
    QObject::connect(&buttons, &QDialogButtonBox::rejected, &dialog, &QDialog::reject);
    if (dialog.exec() != QDialog::Accepted) return;
    const QString dir = QFileDialog::getExistingDirectory(parent, QCoreApplication::translate("Darkeye", "选择 NFO 导出目录"));
    if (dir.isEmpty()) return;
    QProgressDialog progress(heading, QCoreApplication::translate("Darkeye", "取消"), 0, int(ids.size()), parent);
    progress.setWindowModality(Qt::WindowModal);
    int written = 0, skipped = 0, failed = 0;
    QStringList errors;
    for (int i = 0; i < ids.size(); ++i) {
        progress.setValue(i);
        if (progress.wasCanceled()) break;
        error.clear();
        const auto details = repository.findDetailsById(ids[i], &error, locale);
        if (details && !details->work.deleted) {
            QString stem = details->work.serialNumber;
            stem.replace(QRegularExpression(QStringLiteral(R"re([<>:"/\\|?*\x00-\x1f])re")), "_");
            const QString destination = QDir(dir).filePath(stem + ".nfo");
            if (QFileInfo::exists(destination)) { ++skipped; continue; }
            if (exportWork(*details, ExportFormat(formats.currentData().toInt()), paths, destination, locale, &error)) {
                ++written;
                continue;
            }
        }
        ++failed;
        if (errors.size() < 8) errors.append((details ? details->work.serialNumber : QString::number(ids[i])) + " — " + error);
    }
    progress.close();
    QMessageBox::information(parent, heading, QCoreApplication::translate("Darkeye", "已导出 %1，文件已存在 %2，失败 %3，未处理 %4")
        .arg(written).arg(skipped).arg(failed).arg(ids.size() - written - skipped - failed)
        + (errors.isEmpty() ? QString{} : "\n" + errors.join('\n')));
}
}
