#pragma once

#include <QDialog>
#include <QJsonObject>

class QTextEdit;

namespace darkeye
{

// Modal confirmation surface for one immutable, database-bound tag
// merge plan. Closing the dialog or pressing Escape never approves the batch.
class TagMergeDialog final : public QDialog
{
    Q_OBJECT

public:
    explicit TagMergeDialog(const QJsonObject &planSummary, QWidget *parent = nullptr);
    [[nodiscard]] bool userConfirmed() const noexcept { return m_confirmed; }

private:
    void fillSummary(const QJsonObject &planSummary);
    void openTagManagement();

    bool m_confirmed = false;
    QTextEdit *m_summaryText = nullptr;
};

} // namespace darkeye
