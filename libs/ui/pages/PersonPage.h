#pragma once

#include "darkeye_ui/base/LazyWidget.h"
#include "darkeye_ui/theme/ThemeService.h"
#include "database/repositories/PersonRepository.h"
#include "services/collection/PersonQueryService.h"

#include <QSqlDatabase>

class QComboBox;
class QLabel;
class QPushButton;
class QTimer;

namespace darkeye
{

class CompleterLineEdit;
class LazyScrollArea;

class PersonPage : public LazyWidget
{
    Q_OBJECT

public:
    explicit PersonPage(PersonKind kind, QSqlDatabase publicDatabase, QSqlDatabase privateDatabase,
                        ThemeService &themeService, QString imageDirectory = {},
                        QWidget *parent = nullptr);

    void refresh();
    void refreshWorkCounts(bool publicWorksChanged);
    void scrollByStep(int direction);
    [[nodiscard]] QPixmap grabLoadedCards();
    [[nodiscard]] PersonKind kind() const noexcept;
    [[nodiscard]] QSet<qint64> filteredPersonIds();
    [[nodiscard]] QSet<qint64> relatedWorkIds();

signals:
    void detailRequested(PersonKind kind, qint64 personId, const QString &name = {});
    void editRequested(PersonKind kind, qint64 personId);
    void filteredPeopleChanged();
    void initialPeopleDownloadRequested();

private:
    void lazyLoad() override;
    void buildUi();
    void applyFilters();
    void refreshCards();
    bool updateMembership();
    void clearFilters();
    void updateCount(QString error);
    [[nodiscard]] PersonQuery currentQuery() const;
    [[nodiscard]] QList<QWidget *> loadCardPage(int pageSize);

    PersonKind m_kind;
    QSqlDatabase m_publicDatabase;
    PersonRepository m_repository;
    PersonQueryService m_queries;
    ThemeService &m_themeService;
    QString m_imageDirectory;
    CompleterLineEdit *m_nameInput = nullptr;
    QComboBox *m_cupSelector = nullptr;
    QComboBox *m_scopeSelector = nullptr;
    QComboBox *m_sortSelector = nullptr;
    QLabel *m_countLabel = nullptr;
    QPushButton *m_downloadSeedButton = nullptr;
    LazyScrollArea *m_lazyArea = nullptr;
    QTimer *m_filterTimer = nullptr;
    std::optional<PersonSearch> m_appliedSearch;
    std::optional<QSet<qint64>> m_filteredPersonIds;
    std::optional<QSet<qint64>> m_personIds;
    std::optional<QSet<qint64>> m_favoriteIds;
    QList<qint64> m_loadedPersonIds;
    quint32 m_randomSeed = 1;
    quint32 m_randomSeed2 = 1;
};

} // namespace darkeye
