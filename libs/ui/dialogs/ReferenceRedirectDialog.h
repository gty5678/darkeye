#pragma once

#include <QDialog>
#include <QList>

class QComboBox;

namespace darkeye
{

struct ReferenceRecord;

class ReferenceRedirectDialog final : public QDialog
{
public:
    ReferenceRedirectDialog(const QString &kindName, const QList<ReferenceRecord> &records,
                            qint64 selectedSourceId, QWidget *parent);

    [[nodiscard]] qint64 sourceId() const;
    [[nodiscard]] qint64 targetId() const;

private:
    QComboBox *m_source = nullptr;
    QComboBox *m_target = nullptr;
};

} // namespace darkeye
