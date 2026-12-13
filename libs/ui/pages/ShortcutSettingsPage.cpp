#include "ui/pages/SettingsPage.h"

#include "darkeye_ui/components/DesignButton.h"
#include "darkeye_ui/components/DesignLabel.h"
#include "darkeye_ui/components/TokenViews.h"

#include <QActionGroup>
#include <QCoreApplication>
#include <QFile>
#include <QJsonDocument>
#include <QMessageBox>
#include <QSaveFile>
#include <QVBoxLayout>
#include <utility>

namespace darkeye
{

ShortcutSettingsPage::ShortcutSettingsPage(const QString &shortcutsFile, const QActionGroup &actions,
                                           QWidget *parent)
    : LazyWidget(parent), m_shortcutsFile(shortcutsFile), m_actions(actions)
{
}

void ShortcutSettingsPage::lazyLoad()
{
    QFile file(m_shortcutsFile);
    if (file.open(QIODevice::ReadOnly))
    {
        QJsonParseError error;
        const QJsonDocument document = QJsonDocument::fromJson(file.readAll(), &error);
        if (error.error == QJsonParseError::NoError && document.isObject())
        {
            m_userShortcuts = document.object();
        }
    }

    auto *layout = new QVBoxLayout(this);
    for (auto *action : m_actions.actions())
    {
        auto *row = new QWidget(this);
        row->setProperty("designScrollMenuContent", true);
        row->setObjectName(QStringLiteral("ShortcutSettingRow_%1").arg(action->objectName()));
        auto *rowLayout = new QHBoxLayout(row);
        auto *label = new DesignLabel(action->text(), row);
        label->setMinimumWidth(154);
        auto *editor = new TokenKeySequenceEdit(row);
        editor->setFixedWidth(150);
        editor->setKeySequence(action->shortcut());
        auto *reset = new DesignButton(QCoreApplication::translate("Darkeye", "恢复"), row);
        rowLayout->addWidget(label);
        rowLayout->addStretch();
        rowLayout->addWidget(editor);
        rowLayout->addWidget(reset);
        layout->addWidget(row);
        connect(editor, &QKeySequenceEdit::editingFinished, this,
                [this, action, editor] {
                    const auto shortcut = editor->keySequence();
                    if (shortcut == action->shortcut()) return;
                    if (saveShortcut(action->objectName(), shortcut.toString(QKeySequence::PortableText)))
                        action->setShortcut(shortcut);
                    else
                        editor->setKeySequence(action->shortcut());
                });
        connect(reset, &QPushButton::clicked, this,
                [this, action, editor] {
                    if (saveShortcut(action->objectName(), QJsonValue::Undefined)) {
                        action->setShortcut(action->data().value<QKeySequence>());
                        editor->setKeySequence(action->shortcut());
                    }
                });
    }
    layout->addStretch();
    layout->addWidget(
        new DesignLabel(QCoreApplication::translate("Darkeye", "<small>配置保存位置：%1</small>").arg(m_shortcutsFile.toHtmlEscaped()), this));
}

bool ShortcutSettingsPage::saveShortcut(const QString &actionId, const QJsonValue &value)
{
    auto shortcuts = m_userShortcuts;
    shortcuts.insert(actionId, value);
    const auto contents = QJsonDocument(shortcuts).toJson(QJsonDocument::Indented);
    QSaveFile file(m_shortcutsFile);
    if (!file.open(QIODevice::WriteOnly) || file.write(contents) != contents.size() || !file.commit()) {
        QMessageBox::warning(this, QCoreApplication::translate("Darkeye", "快捷键保存失败"), file.errorString());
        return false;
    }
    m_userShortcuts = std::move(shortcuts);
    return true;
}

} // namespace darkeye
