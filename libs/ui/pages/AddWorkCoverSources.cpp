#include "ui/pages/AddWorkTabPage3.h"

#include "darkeye_ui/components/DesignButton.h"
#include "darkeye_ui/components/DesignInput.h"
#include "darkeye_ui/components/ToastNotification.h"
#include "services/media/ImageFetchService.h"
#include "ui/pages/PageScrollArea.h"

#include <QCoreApplication>
#include <QDialog>
#include <QLabel>
#include <QTemporaryDir>
#include <QUrl>
#include <QVBoxLayout>
#include <utility>

namespace darkeye
{

QDialog *AddWorkTabPage3::createCoverSourcesDialog()
{
    auto *editor = new QDialog(this);
    editor->setObjectName(QStringLiteral("WorkCoverSourcesEditor"));
    editor->setWindowTitle(QCoreApplication::translate("Darkeye", "封面来源"));
    editor->resize(620, 300);
    auto *layout = new QVBoxLayout(editor);
    layout->addWidget(new QLabel(QCoreApplication::translate("Darkeye", "越靠上，优先级越高"), editor));

    auto *scrollContainer = new QWidget(editor);
    auto *content = addPageScrollArea(scrollContainer);
    auto *contentLayout = new QVBoxLayout(content);
    contentLayout->setContentsMargins(0, 0, 0, 0);
    m_coverSourceRows = new QVBoxLayout;
    contentLayout->addLayout(m_coverSourceRows);
    contentLayout->addStretch();
    layout->addWidget(scrollContainer, 1);

    auto *addRow = new QHBoxLayout;
    m_coverSourceInput = new DesignLineEdit(editor);
    m_coverSourceInput->setProperty("workControlId", QStringLiteral("WorkCoverSourceUrlInput"));
    m_coverSourceInput->setPlaceholderText(QStringLiteral("https://…"));
    m_coverSourceInput->setAccessibleName(QCoreApplication::translate("Darkeye", "封面 URL"));
    auto *add = new DesignButton(QCoreApplication::translate("Darkeye", "添加"), editor);
    add->setAutoDefault(false);
    add->setObjectName(QStringLiteral("WorkCoverSourceAddButton"));
    addRow->addWidget(m_coverSourceInput, 1);
    addRow->addWidget(add);
    layout->addLayout(addRow);

    auto *close = new DesignButton(QCoreApplication::translate("Darkeye", "关闭"), editor);
    close->setAutoDefault(false);
    layout->addWidget(close, 0, Qt::AlignRight);
    connect(close, &QPushButton::clicked, editor, &QDialog::accept);

    const auto addUrl = [this] {
        const QString text = m_coverSourceInput->text().trimmed();
        if (text.isEmpty())
            return;
        const QUrl url(text, QUrl::StrictMode);
        if (!url.isValid() || url.host().isEmpty()
            || (url.scheme() != QStringLiteral("http") && url.scheme() != QStringLiteral("https"))) {
            Toast::showWarning(m_coverSourcesDialog, QCoreApplication::translate("Darkeye", "请输入有效的 HTTP 或 HTTPS 封面 URL"),
                               &m_themes);
            return;
        }
        m_coverSourceInput->clear();
        if (m_coverSourceUrls.contains(text))
            return;
        m_coverSourceUrls.append(text);
        refreshCoverSourceRows();
        markEditorChanged();
    };
    connect(add, &QPushButton::clicked, this, addUrl);
    connect(m_coverSourceInput, &QLineEdit::returnPressed, this, addUrl);
    return editor;
}

void AddWorkTabPage3::refreshCoverSourceRows()
{
    while (auto *item = m_coverSourceRows->takeAt(0)) {
        item->widget()->hide();
        item->widget()->deleteLater();
        delete item;
    }
    for (qsizetype index = 0; index < m_coverSourceUrls.size(); ++index) {
        const QString url = m_coverSourceUrls.at(index);
        auto *row = new QWidget(m_coverSourceRows->parentWidget());
        auto *layout = new QHBoxLayout(row);
        layout->setContentsMargins(0, 0, 0, 0);
        auto *address = new DesignLineEdit(row);
        address->setReadOnly(true);
        address->setText(url);
        address->setToolTip(url);
        address->setAccessibleName(QCoreApplication::translate("Darkeye", "封面 URL"));
        const auto button = [row](const QString &text, const QString &name) {
            auto *control = new DesignButton(text, row);
            control->setObjectName(name);
            control->setAutoDefault(false);
            return control;
        };
        auto *moveUp = button(QCoreApplication::translate("Darkeye", "上移"),
                              QStringLiteral("WorkCoverSourceMoveUpButton"));
        moveUp->setEnabled(index > 0);
        auto *moveDown = button(QCoreApplication::translate("Darkeye", "下移"),
                                QStringLiteral("WorkCoverSourceMoveDownButton"));
        moveDown->setEnabled(index + 1 < m_coverSourceUrls.size());
        auto *download = button(QCoreApplication::translate("Darkeye", "下载"),
                                QStringLiteral("WorkCoverSourceDownloadButton"));
        download->setEnabled(m_coverSourceRequestId == 0);
        auto *remove = button(QCoreApplication::translate("Darkeye", "删除"),
                              QStringLiteral("WorkCoverSourceRemoveButton"));
        layout->addWidget(address, 1);
        layout->addWidget(moveUp);
        layout->addWidget(moveDown);
        layout->addWidget(download);
        layout->addWidget(remove);
        m_coverSourceRows->addWidget(row);
        const auto moveSource = [this, index](qsizetype destination) {
            m_coverSourceUrls.move(index, destination);
            refreshCoverSourceRows();
            markEditorChanged();
        };
        connect(moveUp, &QPushButton::clicked, this, [moveSource, index] { moveSource(index - 1); });
        connect(moveDown, &QPushButton::clicked, this, [moveSource, index] { moveSource(index + 1); });
        connect(download, &QPushButton::clicked, this, [this, url] { downloadCoverSource(url); });
        connect(remove, &QPushButton::clicked, this, [this, url] {
            m_coverSourceUrls.removeAll(url);
            refreshCoverSourceRows();
            markEditorChanged();
        });
    }
}

void AddWorkTabPage3::loadCoverSources(const QStringList &urls)
{
    cancelCoverSourceDownload();
    m_coverSourceUrls = urls;
    m_loadedCoverSourceUrls = m_coverSourceUrls;
    m_coverSourceInput->clear();
    refreshCoverSourceRows();
}

void AddWorkTabPage3::downloadCoverSource(const QString &url)
{
    if (m_coverSourceRequestId || m_workUnavailable || m_loadingWorkAsync)
        return;
    if (!m_coverSourceDownloadDirectory || !m_coverSourceDownloadDirectory->isValid())
        m_coverSourceDownloadDirectory = std::make_unique<QTemporaryDir>();
    if (!m_coverSourceDownloadDirectory->isValid()) {
        Toast::showError(m_coverSourcesDialog, QCoreApplication::translate("Darkeye", "无法创建封面下载临时目录"), &m_themes);
        return;
    }
    m_coverSourceRequestId = m_coverSourceFetch->fetchToJpeg(
        QUrl(url.trimmed()), m_coverSourceDownloadDirectory->filePath(QStringLiteral("cover.jpg")));
    refreshCoverSourceRows();
    Toast::showMessage(m_coverSourcesDialog, QCoreApplication::translate("Darkeye", "正在下载封面…"),
                       Toast::Level::Info, 2500, &m_themes);
}

void AddWorkTabPage3::cancelCoverSourceDownload()
{
    const quint64 requestId = std::exchange(m_coverSourceRequestId, 0);
    if (requestId)
        m_coverSourceFetch->cancel(requestId);
}

} // namespace darkeye
