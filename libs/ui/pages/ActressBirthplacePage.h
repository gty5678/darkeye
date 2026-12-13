#pragma once

#include "darkeye_ui/base/LazyWidget.h"

#include <QSet>
#include <QSqlDatabase>

namespace darkeye
{

class ThemeService;

class ActressBirthplacePage final : public LazyWidget
{
    Q_OBJECT

public:
    explicit ActressBirthplacePage(QSqlDatabase publicDatabase, ThemeService &themeService,
                                   QWidget *parent = nullptr);

    [[nodiscard]] QWidget *captureContent();
    [[nodiscard]] QSet<qint64> selectedActressIds() const;
    void refresh();

signals:
    void actressDetailRequested(qint64 actressId);
    void selectedActressIdsChanged();

private:
    void lazyLoad() override;

    QSqlDatabase m_publicDatabase;
    ThemeService &m_themeService;
    QWidget *m_chart = nullptr;
};

} // namespace darkeye
