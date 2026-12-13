#include "ui/components/FanartStripWidget.h"
#include "darkeye_ui/theme/Spacing.h"
#include "ui/components/FanartFiles.h"

#include "services/ImageFetchService.h"
#include "darkeye_ui/theme/IconProvider.h"
#include "utils/MediaUtils.h"

#include <QCoreApplication>
#include <QDir>
#include <QDialog>
#include <QApplication>
#include <QFile>
#include <QFileDialog>
#include <QFileInfo>
#include <QFrame>
#include <QHBoxLayout>
#include <QImage>
#include <QImageReader>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QLabel>
#include <QKeyEvent>
#include <QLineEdit>
#include <QMouseEvent>
#include <QPainter>
#include <QPixmap>
#include <QPushButton>
#include <QResizeEvent>
#include <QScrollArea>
#include <QScrollBar>
#include <QSet>
#include <QUrl>
#include <QToolButton>
#include <QTimer>
#include <QUuid>
#include <QVBoxLayout>
#include <QWheelEvent>
#include <algorithm>
#include <functional>
#include <utility>

namespace darkeye
{
namespace
{
constexpr int fanartThumbSide = 100;
constexpr int fanartThumbMargin = Spacing::XS;
constexpr int fanartThumbCell = fanartThumbSide + 2 * fanartThumbMargin;

class FanartPreviewImage final : public QLabel
{
public:
    using QLabel::QLabel;

    void showImage(const QPixmap &source, const QString &placeholder)
    {
        m_source = source;
        if (m_source.isNull())
        {
            clear();
            setText(placeholder);
        }
        else
            scaleImage();
    }

protected:
    void resizeEvent(QResizeEvent *event) override
    {
        QLabel::resizeEvent(event);
        if (!m_source.isNull())
            scaleImage();
    }

private:
    void scaleImage()
    {
        setPixmap(m_source.scaled(size(), Qt::KeepAspectRatio, Qt::SmoothTransformation));
    }
    QPixmap m_source;
};

class FanartPreviewDialog final : public QDialog
{
public:
    using QDialog::QDialog;
    std::function<void(int)> navigate;

protected:
    bool eventFilter(QObject *watched, QEvent *event) override
    {
        // QPushButton consumes arrow keys for focus traversal before they can
        // reach the dialog. Handle navigation first, except in the URL editor.
        if (event->type() == QEvent::KeyPress && !qobject_cast<QLineEdit *>(watched))
        {
            auto *key = static_cast<QKeyEvent *>(event);
            if (navigate && (key->key() == Qt::Key_Left || key->key() == Qt::Key_Right))
            {
                navigate(key->key() == Qt::Key_Left ? -1 : 1);
                key->accept();
                return true;
            }
        }
        return QDialog::eventFilter(watched, event);
    }

    void keyPressEvent(QKeyEvent *event) override
    {
        if (navigate && !qobject_cast<QLineEdit *>(focusWidget()) &&
            (event->key() == Qt::Key_Left || event->key() == Qt::Key_Right))
        {
            navigate(event->key() == Qt::Key_Left ? -1 : 1);
            event->accept();
            return;
        }
        QDialog::keyPressEvent(event);
    }
};

class FanartHorizontalScrollArea final : public QScrollArea
{
public:
    using QScrollArea::QScrollArea;

protected:
    void wheelEvent(QWheelEvent *event) override
    {
        QScrollBar *bar = horizontalScrollBar();
        const QPoint pixelDelta = event->pixelDelta();
        if (!pixelDelta.isNull())
        {
            const int delta = pixelDelta.x() != 0 ? pixelDelta.x() : pixelDelta.y();
            bar->setValue(bar->value() - delta);
            event->accept();
            return;
        }
        const QPoint angleDelta = event->angleDelta();
        const int delta = angleDelta.y() != 0 ? angleDelta.y() : angleDelta.x();
        if (delta != 0)
        {
            bar->setValue(bar->value() - delta);
            event->accept();
            return;
        }
        QScrollArea::wheelEvent(event);
    }
};

class FanartRemoveButton final : public QToolButton
{
public:
    using QToolButton::QToolButton;

protected:
    void paintEvent(QPaintEvent *event) override
    {
        QToolButton::paintEvent(event);

        QPainter painter(this);
        painter.setRenderHint(QPainter::Antialiasing);
        const QPointF center = QRectF(rect()).center();
        const QLineF cross[] = {
            {center - QPointF(3.5, 3.5), center + QPointF(3.5, 3.5)},
            {center - QPointF(3.5, -3.5), center + QPointF(3.5, -3.5)},
        };
        painter.setPen(QPen(QColor(0, 0, 0, 130), 2.75, Qt::SolidLine, Qt::RoundCap));
        painter.drawLines(cross, 2);
        painter.setPen(QPen(Qt::white, 1.25, Qt::SolidLine, Qt::RoundCap));
        painter.drawLines(cross, 2);
    }
};

class FanartThumbCell final : public QFrame
{
public:
    FanartThumbCell(std::function<void()> clicked, std::function<void()> removeRequested,
                    QWidget *parent = nullptr)
        : QFrame(parent), m_clicked(std::move(clicked)),
          m_removeRequested(std::move(removeRequested))
    {
        setObjectName(QStringLiteral("FanartCell"));
        setStyleSheet(QStringLiteral("QFrame#FanartCell, QFrame#FanartAddPlaceholder { background: transparent; border: none; padding: 0; margin: 0; }"));
        setFrameShape(QFrame::NoFrame);
        setFixedSize(fanartThumbCell, fanartThumbCell);
        auto *layout = new QVBoxLayout(this);
        layout->setContentsMargins(fanartThumbMargin, fanartThumbMargin,
                                   fanartThumbMargin, fanartThumbMargin);
        m_label = new QLabel(this);
        m_label->setStyleSheet(QStringLiteral("border: none; padding: 0; margin: 0; background: transparent;"));
        m_label->setAlignment(Qt::AlignCenter);
        m_label->setFixedSize(fanartThumbSide, fanartThumbSide);
        m_label->setAttribute(Qt::WA_TransparentForMouseEvents);
        layout->addWidget(m_label, 0, Qt::AlignCenter);
        m_close = new FanartRemoveButton(this);
        m_close->setFixedSize(20, 20);
        m_close->setAutoRaise(true);
        m_close->setToolTip(QCoreApplication::translate("Darkeye", "删除"));
        m_close->setAccessibleName(QCoreApplication::translate("Darkeye", "删除剧照"));
        m_close->setStyleSheet(QStringLiteral(
            "QToolButton { background: transparent; border: none; border-radius: 5px; }"
            "QToolButton:hover, QToolButton:focus { background: rgba(0,0,0,0.26); }"
            "QToolButton:pressed { background: rgba(0,0,0,0.42); }"));
        connect(m_close, &QToolButton::clicked, this, [this] {
            if (m_removeRequested) m_removeRequested();
        });
        m_close->hide();
        applyStyle();
    }

    void setThumbnail(const QString &path, bool urlButNoImage)
    {
        m_label->clear();
        const QPixmap pixmap(path);
        if (!pixmap.isNull())
        {
            m_label->setPixmap(pixmap.scaled(fanartThumbSide, fanartThumbSide,
                                              Qt::KeepAspectRatio,
                                              Qt::SmoothTransformation));
        }
        else
        {
            m_label->setText(urlButNoImage ? QCoreApplication::translate("Darkeye", "图片未下载") : QStringLiteral("-"));
            if (urlButNoImage) m_label->setStyleSheet(QStringLiteral("font-size: 8pt;"));
        }
    }

    void setAddPlaceholder()
    {
        m_isAddPlaceholder = true;
        m_label->setText(QStringLiteral("+"));
        m_label->setStyleSheet(QStringLiteral("color: #8b909a; font-size: 28px; font-weight: 300;"));
        m_close->hide();
        applyStyle();
    }

    void setEditMode(bool enabled)
    {
        m_close->setVisible(enabled && !m_isAddPlaceholder);
        if (enabled) m_close->raise();
    }

protected:
    void paintEvent(QPaintEvent *event) override
    {
        QFrame::paintEvent(event);
        if (!m_isAddPlaceholder)
            return;
        QPainter painter(this);
        painter.setRenderHint(QPainter::Antialiasing);
        painter.setPen(QPen(QColor("#9aa0a6"), 2, Qt::DashLine));
        painter.setBrush(Qt::NoBrush);
        const QRectF border = QRectF(rect()).adjusted(1, 1, -1, -1);
        painter.drawRoundedRect(border, 4, 4);
    }

    void resizeEvent(QResizeEvent *event) override
    {
        QFrame::resizeEvent(event);
        m_close->move(width() - m_close->width() - 2, 2);
    }

    void mousePressEvent(QMouseEvent *event) override
    {
        m_pressed = event->button() == Qt::LeftButton;
        m_pressPosition = event->position();
        QFrame::mousePressEvent(event);
    }

    void mouseMoveEvent(QMouseEvent *event) override
    {
        if ((event->position() - m_pressPosition).manhattanLength() > QApplication::startDragDistance())
            m_pressed = false;
        QFrame::mouseMoveEvent(event);
    }

    void mouseReleaseEvent(QMouseEvent *event) override
    {
        const bool clicked = m_pressed && event->button() == Qt::LeftButton &&
                             rect().contains(event->position().toPoint());
        m_pressed = false;
        QFrame::mouseReleaseEvent(event);
        if (clicked && m_clicked)
            m_clicked();
    }

    void mouseDoubleClickEvent(QMouseEvent *event) override
    {
        m_pressed = false;
        event->accept();
    }

private:
    void applyStyle()
    {
        // Paint the outline without changing the frame's contents rect: a QSS
        // border consumes layout space and displaces the fixed-size thumbnail.
        update();
    }

    QLabel *m_label = nullptr;
    QToolButton *m_close = nullptr;
    QPointF m_pressPosition;
    std::function<void()> m_clicked;
    std::function<void()> m_removeRequested;
    bool m_pressed = false;
    bool m_isAddPlaceholder = false;
};
} // namespace

QString FanartEntry::resolvedPath(const QString &fanartDirectory,
                                  const QString &legacyCoverDirectory) const
{
    if (!localPath.isEmpty() && QFileInfo(localPath).isFile())
        return localPath;
    if (file.isEmpty() || QFileInfo(file).fileName() != file)
        return {};
    const QString fanartPath = QDir(fanartDirectory).filePath(file);
    if (QFileInfo(fanartPath).isFile())
        return fanartPath;
    if (legacyCoverDirectory.isEmpty())
        return {};
    const QString legacyPath = QDir(legacyCoverDirectory).filePath(file);
    return QFileInfo(legacyPath).isFile() ? legacyPath : QString();
}

FanartStripWidget::FanartStripWidget(QString fanartDirectory, QString legacyCoverDirectory,
                                     QUrl imageFetchEndpoint, QWidget *parent)
    : QWidget(parent), m_fanartDirectory(QDir::cleanPath(std::move(fanartDirectory))),
      m_legacyCoverDirectory(QDir::cleanPath(std::move(legacyCoverDirectory)))
{
    qRegisterMetaType<QList<FanartEntry>>();
    setObjectName(QStringLiteral("FanartStripWidget"));
    setAttribute(Qt::WA_StyledBackground);
    setFocusPolicy(Qt::ClickFocus);
    auto *root = new QVBoxLayout(this);
    // Reserve the warning frame so the scroll area's viewport cannot cover it.
    root->setContentsMargins(Spacing::inset(Spacing::XS));
    root->setSpacing(Spacing::ControlGap);

    auto *scroll = new FanartHorizontalScrollArea(this);
    scroll->setObjectName(QStringLiteral("FanartScrollArea"));
    scroll->setWidgetResizable(true);
    scroll->setFrameShape(QFrame::NoFrame);
    scroll->setHorizontalScrollBarPolicy(Qt::ScrollBarAlwaysOff);
    scroll->setVerticalScrollBarPolicy(Qt::ScrollBarAlwaysOff);
    scroll->setMinimumHeight(fanartThumbCell + 8);
    auto *strip = new QWidget(scroll);
    strip->setObjectName(QStringLiteral("FanartStripContent"));
    m_stripLayout = new QHBoxLayout(strip);
    m_stripLayout->setContentsMargins(Spacing::Panel);
    m_stripLayout->setSpacing(Spacing::ToolbarGap);
    m_stripLayout->setAlignment(Qt::AlignLeft | Qt::AlignVCenter);
    scroll->setWidget(strip);
    root->addWidget(scroll, 1);

    m_imageFetch = new ImageFetchService(std::move(imageFetchEndpoint), this);
    connect(m_imageFetch, &ImageFetchService::requestFinished, this,
            [this](quint64 requestId, bool succeeded, const QString &destinationPath,
                   QString errorMessage)
            {
                if (requestId != m_activeRequestId)
                    return;
                const int index = m_activeDownloadIndex;
                m_activeRequestId = 0;
                m_activeDownloadIndex = -1;
                if (succeeded)
                {
                    const FanartEntry previous = m_entries.at(index);
                    FanartEntry entry{m_downloadUrl, previous.file, destinationPath, previous.id};
                    if (m_mode == Mode::Display)
                    {
                        entry.file = fanart::storeImage(m_fanartDirectory, m_serial, index + 1,
                                                       destinationPath, &errorMessage, true);
                        entry.localPath.clear();
                        QFile::remove(destinationPath);
                        succeeded = !entry.file.isEmpty();
                        if (succeeded && m_commitDownload &&
                            !m_commitDownload(index, previous, entry, &errorMessage))
                        {
                            QFile::remove(QDir(m_fanartDirectory).filePath(entry.file));
                            succeeded = false;
                        }
                    }
                    if (succeeded)
                    {
                        removeStagedImage(previous.localPath);
                        m_entries[index] = entry;
                        if (m_mode == Mode::Display && !m_previewOpen)
                            sortNumberedEntries(m_serial, m_entries);
                    }
                }
                rebuild();
                if (succeeded)
                    emit fanartChanged(m_entries);
                else if (!errorMessage.isEmpty())
                    emit imageRejected(errorMessage);
                // A preview may start the newly selected image from fanartChanged.
                emit downloadStateChanged(downloadInProgress());
            });
    rebuild();
}

void FanartStripWidget::setEntries(const QList<FanartEntry> &entries)
{
    if (downloadInProgress())
    {
        const quint64 requestId = m_activeRequestId;
        m_activeRequestId = 0;
        m_activeDownloadIndex = -1;
        m_imageFetch->cancel(requestId);
        emit downloadStateChanged(false);
    }
    for (const auto &existing : std::as_const(m_entries))
    {
        if (isStagedImage(existing.localPath) &&
            std::none_of(entries.cbegin(), entries.cend(), [&existing](const FanartEntry &entry) {
                return entry.localPath == existing.localPath;
            }))
            removeStagedImage(existing.localPath);
    }
    m_entries = entries;
    rebuild();
}

QList<FanartEntry> FanartStripWidget::entries() const
{
    return m_entries;
}

void FanartStripWidget::setDownloadCommit(const QString &serial, DownloadCommit commit)
{
    m_serial = serial;
    m_commitDownload = std::move(commit);
}

void FanartStripWidget::sortNumberedEntries(const QString &serial, QList<FanartEntry> &entries)
{
    const QString prefix = fanart::filePrefix(serial);
    if (prefix.isEmpty())
        return;

    QList<qsizetype> positions;
    QList<std::pair<qlonglong, FanartEntry>> numbered;
    for (qsizetype index = 0; index < entries.size(); ++index)
    {
        const QString &file = entries.at(index).file;
        if (!file.startsWith(prefix) || !file.endsWith(QStringLiteral(".jpg")))
            continue;
        bool valid = false;
        const auto number = file.sliced(prefix.size(), file.size() - prefix.size() - 4)
                                .toLongLong(&valid);
        if (!valid || number <= 0)
            continue;
        positions.append(index);
        numbered.append({number, entries.at(index)});
    }
    std::stable_sort(numbered.begin(), numbered.end(), [](const auto &left, const auto &right) {
        return left.first < right.first;
    });
    for (qsizetype index = 0; index < positions.size(); ++index)
        entries[positions.at(index)] = numbered.at(index).second;
}

bool FanartStripWidget::isStagedImage(const QString &path) const
{
    return !path.isEmpty() && m_downloadDirectory.isValid() &&
           QFileInfo(path).absolutePath() == m_downloadDirectory.path();
}

void FanartStripWidget::removeStagedImage(const QString &path)
{
    if (isStagedImage(path))
        QFile::remove(path);
}

void FanartStripWidget::setCanAdd(bool canAdd)
{
    m_canAdd = canAdd;
    if (m_mode == Mode::Edit)
        rebuild();
}

void FanartStripWidget::setMode(Mode mode)
{
    if (m_mode == mode)
        return;
    m_mode = mode;
    rebuild();
}

bool FanartStripWidget::addLocalImage(const QString &path, QString *errorMessage)
{
    if (downloadInProgress())
    {
        if (errorMessage != nullptr)
            *errorMessage = QCoreApplication::translate("Darkeye", "请等待剧照下载完成");
        return false;
    }
    if (!m_canAdd)
    {
        if (errorMessage != nullptr)
            *errorMessage = QCoreApplication::translate("Darkeye", "请先填写番号后再添加剧照");
        return false;
    }
    QImageReader reader(path);
    if (!reader.canRead())
    {
        const QString message = QCoreApplication::translate("Darkeye", "不是可读取的图片文件：%1").arg(path);
        if (errorMessage != nullptr)
            *errorMessage = message;
        emit imageRejected(message);
        return false;
    }
    m_entries.append({{}, {}, QDir::cleanPath(path)});
    rebuild();
    emit fanartChanged(m_entries);
    return true;
}

bool FanartStripWidget::addImageUrl(const QString &url, QString *errorMessage)
{
    const QUrl source(url.trimmed());
    QString error;
    if (m_mode != Mode::Edit || !m_canAdd)
        error = QCoreApplication::translate("Darkeye", "当前无法添加剧照");
    else if (downloadInProgress())
        error = QCoreApplication::translate("Darkeye", "请等待剧照下载完成");
    else if (!source.isValid() || source.host().isEmpty() ||
             (source.scheme() != QStringLiteral("http") && source.scheme() != QStringLiteral("https")))
        error = QCoreApplication::translate("Darkeye", "请输入有效的 HTTP 或 HTTPS 图片网址");
    if (!error.isEmpty())
    {
        if (errorMessage) *errorMessage = error;
        return false;
    }
    m_entries.append({url.trimmed(), {}, {}});
    rebuild();
    emit fanartChanged(m_entries);
    return true;
}

void FanartStripWidget::mergeRemoteUrls(const QStringList &urls)
{
    QSet<QString> seen;
    for (const FanartEntry &entry : std::as_const(m_entries))
        seen.insert(entry.url);
    const qsizetype originalSize = m_entries.size();
    for (const QString &url : urls)
    {
        if (!url.isEmpty() && !seen.contains(url))
        {
            m_entries.append({url, {}, {}});
            seen.insert(url);
        }
    }
    if (m_entries.size() != originalSize)
    {
        rebuild();
        emit fanartChanged(m_entries);
    }
}

bool FanartStripWidget::removeEntry(int index)
{
    if (downloadInProgress() || index < 0 || index >= m_entries.size())
        return false;
    removeStagedImage(m_entries.takeAt(index).localPath);
    rebuild();
    emit fanartChanged(m_entries);
    return true;
}

bool FanartStripWidget::moveEntry(int from, int to)
{
    if (downloadInProgress() || from < 0 || from >= m_entries.size() || to < 0 ||
        to >= m_entries.size() || from == to)
        return false;
    m_entries.move(from, to);
    rebuild();
    emit fanartChanged(m_entries);
    return true;
}

bool FanartStripWidget::downloadEntry(int index)
{
    return index >= 0 && index < m_entries.size() && startDownload(index, m_entries.at(index).url);
}

bool FanartStripWidget::startDownload(int index, const QString &url)
{
    if (downloadInProgress())
        return false;
    if (!m_downloadDirectory.isValid())
    {
        emit imageRejected(m_downloadDirectory.errorString());
        return false;
    }
    m_downloadUrl = url.trimmed();
    m_activeDownloadIndex = index;
    const QString staging = m_downloadDirectory.filePath(
        QUuid::createUuid().toString(QUuid::WithoutBraces) + QStringLiteral(".jpg"));
    m_activeRequestId = m_imageFetch->fetchToJpeg(QUrl(m_downloadUrl), staging);
    rebuild();
    emit downloadStateChanged(true);
    return true;
}

bool FanartStripWidget::downloadInProgress() const noexcept
{
    return m_activeRequestId != 0;
}

bool FanartStripWidget::finalizedEntries(const QString &serialNumber,
                                         QList<FanartEntry> *finalEntries,
                                         QStringList *createdFiles, QString *errorMessage) const
{
    if (downloadInProgress())
    {
        if (errorMessage != nullptr)
            *errorMessage = QCoreApplication::translate("Darkeye", "请等待剧照下载完成后再保存作品");
        return false;
    }
    if (finalEntries == nullptr || createdFiles == nullptr)
    {
        if (errorMessage != nullptr)
            *errorMessage = QCoreApplication::translate("Darkeye", "未提供剧照保存结果");
        return false;
    }
    finalEntries->clear();
    createdFiles->clear();
    if (serialNumber.trimmed().isEmpty())
    {
        if (errorMessage)
            *errorMessage = QCoreApplication::translate("Darkeye", "番号不能为空");
        return false;
    }

    for (qsizetype index = 0; index < m_entries.size(); ++index)
    {
        FanartEntry entry = m_entries.at(index);
        entry.url = entry.url.trimmed();
        entry.file = entry.file.trimmed();
        entry.localPath = entry.localPath.trimmed();
        if (!entry.localPath.isEmpty())
        {
            const QString name = fanart::storeImage(m_fanartDirectory, serialNumber, index + 1,
                                                    entry.localPath, errorMessage,
                                                    isStagedImage(entry.localPath));
            if (name.isEmpty())
            {
                for (const QString &created : std::as_const(*createdFiles))
                    QFile::remove(created);
                finalEntries->clear();
                createdFiles->clear();
                return false;
            }
            createdFiles->append(QDir(m_fanartDirectory).filePath(name));
            entry.file = name;
            entry.localPath.clear();
        }
        if (!entry.url.isEmpty() || !entry.file.isEmpty())
            finalEntries->append(entry);
    }
    return true;
}

bool FanartStripWidget::parseJson(const QString &json, QList<FanartEntry> *entries,
                                  QString *errorMessage)
{
    if (entries == nullptr)
        return false;
    entries->clear();
    if (json.trimmed().isEmpty())
        return true;
    QJsonParseError parseError;
    const QJsonDocument document = QJsonDocument::fromJson(json.toUtf8(), &parseError);
    if (parseError.error != QJsonParseError::NoError || !document.isArray())
    {
        if (errorMessage != nullptr)
            *errorMessage =
                parseError.error == QJsonParseError::NoError
                    ? QCoreApplication::translate("Darkeye", "剧照 JSON 无效：根节点必须是数组")
                    : QCoreApplication::translate("Darkeye", "剧照 JSON 无效：%1").arg(parseError.errorString());
        return false;
    }
    for (const QJsonValue &value : document.array())
    {
        if (!value.isObject())
            continue;
        const QJsonObject object = value.toObject();
        const FanartEntry entry{object.value(QStringLiteral("url")).toString().trimmed(),
                                object.value(QStringLiteral("file")).toString().trimmed(),
                                {}, object.value(QStringLiteral("id")).toInteger()};
        if (!entry.url.isEmpty() || !entry.file.isEmpty())
            entries->append(entry);
    }
    return true;
}

QString FanartStripWidget::toJson(const QList<FanartEntry> &entries)
{
    QJsonArray array;
    for (const FanartEntry &entry : entries)
    {
        const QString url = entry.url.trimmed();
        const QString file = entry.file.trimmed();
        if (url.isEmpty() && file.isEmpty())
            continue;
        QJsonObject object;
        if (entry.id > 0)
            object.insert(QStringLiteral("id"), entry.id);
        object.insert(QStringLiteral("url"), url);
        object.insert(QStringLiteral("file"), file);
        array.append(object);
    }
    return array.isEmpty() ? QString()
                           : QString::fromUtf8(QJsonDocument(array).toJson(QJsonDocument::Compact));
}

void FanartStripWidget::chooseImage()
{
    QDialog dialog(this);
    dialog.setWindowTitle(QCoreApplication::translate("Darkeye", "添加剧照"));
    dialog.resize(460, 160);
    auto *layout = new QVBoxLayout(&dialog);
    layout->addWidget(new QLabel(QCoreApplication::translate("Darkeye", "图片网址："), &dialog));
    auto *url = new QLineEdit(&dialog);
    url->setPlaceholderText(QStringLiteral("https://…"));
    layout->addWidget(url);
    auto *error = new QLabel(&dialog);
    error->setWordWrap(true);
    layout->addWidget(error);
    auto *buttons = new QHBoxLayout;
    auto *local = new QPushButton(QCoreApplication::translate("Darkeye", "选择本地图片…"), &dialog);
    auto *add = new QPushButton(QCoreApplication::translate("Darkeye", "添加网址"), &dialog);
    auto *cancel = new QPushButton(QCoreApplication::translate("Darkeye", "取消"), &dialog);
    add->setDefault(true);
    local->setAutoDefault(false);
    cancel->setAutoDefault(false);
    buttons->addWidget(local);
    buttons->addStretch();
    buttons->addWidget(add);
    buttons->addWidget(cancel);
    layout->addLayout(buttons);
    connect(add, &QPushButton::clicked, &dialog, [this, &dialog, url, error] {
        QString message;
        if (addImageUrl(url->text(), &message))
            dialog.accept();
        else
            error->setText(message);
    });
    connect(local, &QPushButton::clicked, &dialog, [this, &dialog, error] {
        const QString path = QFileDialog::getOpenFileName(
            &dialog, QCoreApplication::translate("Darkeye", "选择剧照"), {},
            QCoreApplication::translate("Darkeye", "图片文件 (*.jpg *.jpeg *.png *.webp *.bmp *.gif)"));
        if (path.isEmpty()) return;
        QString message;
        if (addLocalImage(path, &message))
            dialog.accept();
        else
            error->setText(message);
    });
    connect(cancel, &QPushButton::clicked, &dialog, &QDialog::reject);
    dialog.exec();
}

void FanartStripWidget::showPreview(int index)
{
    if (index < 0 || index >= m_entries.size())
        return;

    FanartPreviewDialog dialog(this);
    dialog.setObjectName(QStringLiteral("FanartPreviewDialog"));
    // The DVD overlay uses transparent QWidget backgrounds. A top-level
    // preview needs its own opaque surface instead of inheriting that rule.
    dialog.setStyleSheet(QStringLiteral(
        "QDialog#FanartPreviewDialog { background-color: palette(window); color: palette(window-text); }"
        "QDialog#FanartPreviewDialog QLabel { color: palette(window-text); }"
        "QPushButton#FanartRevealButton {"
        "  background-color: palette(button); color: palette(button-text);"
        "  border: 1px solid palette(mid); border-radius: 6px; padding: 2px 8px;"
        "}"
        "QPushButton#FanartRevealButton:hover, QPushButton#FanartRevealButton:focus {"
        "  border-color: palette(highlight);"
        "}"
        "QPushButton#FanartRevealButton:pressed { background-color: palette(midlight); }"));
    dialog.setAutoFillBackground(true);
    dialog.setWindowTitle(QStringLiteral("Fanart"));
    dialog.resize(440, 560);
    auto *layout = new QVBoxLayout(&dialog);
    auto *image = new FanartPreviewImage(&dialog);
    image->setObjectName(QStringLiteral("FanartPreviewImage"));
    image->setAlignment(Qt::AlignCenter);
    image->setMinimumSize(600, 600);
    image->setStyleSheet(QStringLiteral("QLabel { background-color: transparent; border: none; }"));
    image->setSizePolicy(QSizePolicy::Ignored, QSizePolicy::Ignored);
    layout->addWidget(image, 1);

    auto *position = new QLabel(&dialog);
    position->setAlignment(Qt::AlignCenter);
    auto *navigation = new QHBoxLayout;
    auto *previous = new QPushButton(&dialog);
    auto *next = new QPushButton(&dialog);
    previous->setIcon(IconProvider::builtIn(QStringLiteral("arrow_left"), QSize(18, 18),
                                           palette().color(QPalette::ButtonText)));
    next->setIcon(IconProvider::builtIn(QStringLiteral("arrow_right"), QSize(18, 18),
                                       palette().color(QPalette::ButtonText)));
    previous->setIconSize(QSize(18, 18));
    next->setIconSize(QSize(18, 18));
    previous->setToolTip(QCoreApplication::translate("Darkeye", "上一张"));
    next->setToolTip(QCoreApplication::translate("Darkeye", "下一张"));
    previous->setObjectName(QStringLiteral("FanartPrevious"));
    next->setObjectName(QStringLiteral("FanartNext"));
    previous->setAutoDefault(false);
    next->setAutoDefault(false);
    navigation->addWidget(previous);
    navigation->addWidget(position, 1);
    navigation->addWidget(next);
    layout->addLayout(navigation);

    layout->addWidget(new QLabel(QCoreApplication::translate("Darkeye", "图片网址："), &dialog));
    auto *url = new QLineEdit(&dialog);
    url->setReadOnly(m_mode == Mode::Display);
    url->setPlaceholderText(QCoreApplication::translate("Darkeye", "图片网址"));
    auto *download = new QPushButton(QCoreApplication::translate("Darkeye", "下载"), &dialog);
    download->setIcon(IconProvider::builtIn(QStringLiteral("arrow_down_to_line"), QSize(18, 18),
                                           palette().color(QPalette::ButtonText)));
    download->setIconSize(QSize(18, 18));
    download->setAutoDefault(false);
    auto *urlRow = new QHBoxLayout;
    urlRow->addWidget(url, 1);
    urlRow->addWidget(download);
    layout->addLayout(urlRow);

    auto *actions = new QHBoxLayout;
    auto *reveal = new QPushButton(QCoreApplication::translate("Darkeye", "打开图片所在位置"), &dialog);
    reveal->setObjectName(QStringLiteral("FanartRevealButton"));
    reveal->setAutoDefault(false);
    actions->addWidget(reveal);
    actions->addStretch();
    auto *confirm = new QPushButton(QCoreApplication::translate("Darkeye", "确定"), &dialog);
    confirm->setObjectName(QStringLiteral("DesignButton"));
    confirm->setProperty("variant", QStringLiteral("primary"));
    confirm->setDefault(true);
    auto *cancel = new QPushButton(QCoreApplication::translate("Darkeye", "取消"), &dialog);
    actions->addWidget(confirm);
    actions->addWidget(cancel);
    if (m_mode == Mode::Display)
    {
        confirm->hide();
        confirm->setDefault(false);
        cancel->setText(QCoreApplication::translate("Darkeye", "关闭"));
        cancel->setDefault(true);
    }
    layout->addLayout(actions);

    int currentIndex = index;
    QStringList draftUrls;
    for (const auto &entry : std::as_const(m_entries))
        draftUrls.append(entry.url);
    connect(url, &QLineEdit::textEdited, &dialog, [&draftUrls, &currentIndex](const QString &text) {
        draftUrls[currentIndex] = text.trimmed();
    });
    QSet<int> autoDownloadAttempted;
    const auto refresh = [this, &currentIndex, &draftUrls, &autoDownloadAttempted, image, position,
                          previous, next, url, download, reveal] {
        if (currentIndex < 0 || currentIndex >= m_entries.size())
            return;
        while (draftUrls.size() < m_entries.size())
            draftUrls.append(m_entries.at(draftUrls.size()).url);
        const FanartEntry &entry = m_entries.at(currentIndex);
        const QString path = entry.resolvedPath(m_fanartDirectory, m_legacyCoverDirectory);
        reveal->setVisible(!path.isEmpty());
        const QPixmap pixmap(path);
        image->showImage(pixmap, draftUrls.at(currentIndex).isEmpty()
                                    ? QCoreApplication::translate("Darkeye", "无预览")
                                    : m_activeDownloadIndex == currentIndex
                                          ? QCoreApplication::translate("Darkeye", "图片未下载，正在下载…")
                                          : QCoreApplication::translate("Darkeye", "图片未下载"));
        position->setText(QStringLiteral("%1 / %2").arg(currentIndex + 1).arg(m_entries.size()));
        previous->setEnabled(m_entries.size() > 1);
        next->setEnabled(m_entries.size() > 1);
        url->setText(draftUrls.at(currentIndex));
        download->setText(downloadInProgress() ? QCoreApplication::translate("Darkeye", "下载中…") : QCoreApplication::translate("Darkeye", "下载"));
        download->setEnabled(!draftUrls.at(currentIndex).isEmpty() && !downloadInProgress());

        // Python's FanartEditDialog downloads an unresolved HTTP(S) entry as soon
        // as the enlarged preview is opened or its navigation changes.
        if (path.isEmpty() && !draftUrls.at(currentIndex).isEmpty() && !downloadInProgress() &&
            !autoDownloadAttempted.contains(currentIndex))
        {
            autoDownloadAttempted.insert(currentIndex);
            startDownload(currentIndex, draftUrls.at(currentIndex));
        }
    };

    dialog.navigate = [this, &currentIndex, refresh](int step) {
        if (m_entries.size() <= 1)
            return;
        currentIndex = (currentIndex + step + m_entries.size()) % m_entries.size();
        refresh();
    };
    connect(previous, &QPushButton::clicked, &dialog, [&dialog] { dialog.navigate(-1); });
    connect(next, &QPushButton::clicked, &dialog, [&dialog] { dialog.navigate(1); });
    connect(reveal, &QPushButton::clicked, &dialog, [this, &currentIndex, refresh] {
        const QString path = m_entries.at(currentIndex).resolvedPath(m_fanartDirectory, m_legacyCoverDirectory);
        if (path.isEmpty())
            refresh();
        else
            utils::revealInFileManager(path);
    });
    connect(download, &QPushButton::clicked, &dialog,
            [this, &currentIndex, &draftUrls, &autoDownloadAttempted, refresh] {
        if (!downloadInProgress())
        {
            autoDownloadAttempted.insert(currentIndex);
            startDownload(currentIndex, draftUrls.at(currentIndex));
        }
        refresh();
    });
    connect(this, &FanartStripWidget::fanartChanged, &dialog, refresh);
    connect(this, &FanartStripWidget::downloadStateChanged, &dialog,
            [refresh](bool) { refresh(); });
    connect(confirm, &QPushButton::clicked, &dialog, [this, &draftUrls, &dialog] {
        if (m_mode == Mode::Edit)
        {
            for (int i = 0; i < m_entries.size() && i < draftUrls.size(); ++i)
                m_entries[i].url = draftUrls.at(i);
            rebuild();
            emit fanartChanged(m_entries);
        }
        dialog.accept();
    });
    connect(cancel, &QPushButton::clicked, &dialog, &QDialog::reject);
    for (auto *widget : dialog.findChildren<QWidget *>())
        widget->installEventFilter(&dialog);
    m_previewOpen = true;
    refresh();
    dialog.exec();
    m_previewOpen = false;
    if (m_mode == Mode::Display)
    {
        sortNumberedEntries(m_serial, m_entries);
        rebuild();
    }
}

void FanartStripWidget::rebuild()
{
    while (QLayoutItem *item = m_stripLayout->takeAt(0))
    {
        if (QWidget *widget = item->widget())
            widget->deleteLater();
        delete item;
    }
    for (int index = 0; index < m_entries.size(); ++index)
    {
        const FanartEntry &entry = m_entries.at(index);
        auto *cell = new FanartThumbCell(
            [this, index] { QTimer::singleShot(0, this, [this, index] { showPreview(index); }); },
            [this, index] { removeEntry(index); }, this);
        cell->setObjectName(QStringLiteral("FanartCell"));
        cell->setToolTip(entry.url.isEmpty() ? entry.file : entry.url);
        cell->setThumbnail(entry.resolvedPath(m_fanartDirectory, m_legacyCoverDirectory),
                           !entry.url.isEmpty());
        cell->setEditMode(m_mode == Mode::Edit);
        m_stripLayout->addWidget(cell);
    }
    if (m_mode == Mode::Edit)
    {
        auto *addCell = new FanartThumbCell(
            [this] { chooseImage(); }, {}, this);
        addCell->setObjectName(QStringLiteral("FanartAddPlaceholder"));
        addCell->setAddPlaceholder();
        addCell->setEditMode(m_mode == Mode::Edit);
        addCell->setEnabled(m_canAdd && !downloadInProgress());
        addCell->setToolTip(QCoreApplication::translate("Darkeye", "点击添加图片网址或本地图片"));
        m_stripLayout->addWidget(addCell);
    }
    m_stripLayout->addStretch();
}

} // namespace darkeye
