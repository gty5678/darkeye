#pragma once

#include "ui/components/IdCheckList.h"

#include <QList>
#include <QRect>
#include <QWidget>

class QLineEdit;
class QListWidget;
class QPushButton;

namespace darkeye
{
class ThemeService;
class OctImage;
class DesignLabel;

class PersonTransferSelector final : public QWidget
{
    Q_OBJECT

public:
    explicit PersonTransferSelector(QString personLabel, QWidget *parent = nullptr,
                                    ThemeService *themes = nullptr);

    void setOptions(const QList<IdLabelOption> &options);
    [[nodiscard]] QList<qint64> selectedIds() const;
    void setSelectedIds(const QList<qint64> &ids);
    void selectId(qint64 id);
    void clearSelection();
    void setModified(bool modified);

signals:
    void selectionChanged();
    void addRequested();
    void detailRequested(qint64 personId);
    void editRequested(qint64 personId);

protected:
    bool eventFilter(QObject *watched, QEvent *event) override;
    void hideEvent(QHideEvent *event) override;

private:
    void rebuildAvailable();
    void rebuildSelected();
    void updateEmptyResults();
    void chooseCurrent();
    void removeId(qint64 id);
    void openPicker();
    void hidePicker();
    void showPortrait(const QString &imagePath, const QRect &anchor);
    void showPersonMenu(qint64 id, const QPoint &position);
    [[nodiscard]] QString optionText(const IdLabelOption &option) const;

    ThemeService *m_themes = nullptr;
    QString m_addLabel;
    QWidget *m_picker = nullptr;
    bool m_appFilterInstalled = false;
    QPushButton *m_addButton = nullptr;
    DesignLabel *m_emptyResults = nullptr;
    OctImage *m_portrait = nullptr;
    QRect m_portraitAnchor;
    QList<IdLabelOption> m_options;
    QList<qint64> m_selectedIds;
    QLineEdit *m_search = nullptr;
    QListWidget *m_available = nullptr;
    QListWidget *m_selected = nullptr;
};

} // namespace darkeye
