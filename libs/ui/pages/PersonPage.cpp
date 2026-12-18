#include "ui/pages/PersonPage.h"
#include "darkeye_ui/theme/Spacing.h"
#include "database/DatabaseManager.h"

#include "darkeye_ui/components/CompleterLineEdit.h"
#include "darkeye_ui/components/DesignComboBox.h"
#include "darkeye_ui/components/DesignButton.h"
#include "darkeye_ui/components/DesignLabel.h"
#include "darkeye_ui/components/InteractionEffects.h"
#include "darkeye_ui/components/LazyScrollArea.h"
#include "darkeye_ui/components/OctImage.h"
#include "darkeye_ui/components/ToastNotification.h"
#include "ui/components/PersonCard.h"

#include "settings/Settings.h"

#include <QCoreApplication>
#include <QComboBox>
#include <QHash>
#include <QHBoxLayout>
#include <QLabel>
#include <QRandomGenerator>
#include <QScrollArea>
#include <QScrollBar>
#include <QSignalBlocker>
#include <QTimer>
#include <QVBoxLayout>
#include <QWheelEvent>

namespace darkeye
{

namespace
{
// Keeps the single-row filter toolbar from imposing its preferred width on the
// page (and therefore on a split pane).  When the pane is narrower than the
// controls the toolbar scrolls horizontally instead of starving its sibling.
class PersonFilterScrollArea final : public QScrollArea
{
public:
    explicit PersonFilterScrollArea(QWidget *parent = nullptr) : QScrollArea(parent)
    {
        setObjectName(QStringLiteral("PersonFilterScrollArea"));
        setFrameShape(QFrame::NoFrame);
        setWidgetResizable(true);
        setFocusPolicy(Qt::NoFocus);
        setHorizontalScrollBarPolicy(Qt::ScrollBarAsNeeded);
        setVerticalScrollBarPolicy(Qt::ScrollBarAlwaysOff);
        setSizePolicy(QSizePolicy::Ignored, QSizePolicy::Fixed);
        connect(horizontalScrollBar(), &QScrollBar::rangeChanged, this,
                [this] { updateGeometry(); });
    }

    QSize sizeHint() const override
    {
        QSize hint = QScrollArea::sizeHint();
        hint.setHeight(toolbarHeight());
        return hint;
    }

    QSize minimumSizeHint() const override { return {0, toolbarHeight()}; }

protected:
    void wheelEvent(QWheelEvent *event) override
    {
        QScrollBar *bar = horizontalScrollBar();
        if (bar->maximum() <= bar->minimum()) {
            event->ignore();
            return;
        }
        const QPoint pixel = event->pixelDelta();
        const QPoint angle = event->angleDelta();
        const int delta = pixel.isNull() ? (angle.x() != 0 ? angle.x() : angle.y()) : pixel.x();
        if (delta == 0) {
            event->ignore();
            return;
        }
        bar->setValue(bar->value() - delta);
        event->accept();
    }

private:
    [[nodiscard]] int toolbarHeight() const
    {
        const int content = widget() ? widget()->sizeHint().height() : 0;
        const bool overflows = horizontalScrollBar()->maximum() > horizontalScrollBar()->minimum();
        const int scrollbar = overflows ? horizontalScrollBar()->sizeHint().height() : 0;
        return content + 2 * frameWidth() + scrollbar;
    }
};
} // namespace

PersonPage::PersonPage(PersonKind kind, QSqlDatabase publicDatabase, QSqlDatabase privateDatabase,
                       ThemeService &themeService, QString imageDirectory, QWidget *parent)
    : LazyWidget(parent), m_kind(kind), m_publicDatabase(publicDatabase), m_repository(publicDatabase),
      m_queries(std::move(publicDatabase), std::move(privateDatabase)), m_themeService(themeService),
      m_imageDirectory(std::move(imageDirectory))
{
}

void PersonPage::lazyLoad()
{
    m_randomSeed = QRandomGenerator::global()->generate();
    m_randomSeed2 = QRandomGenerator::global()->generate();
    buildUi();
    updateMembership();
    m_lazyArea->setViewportItemHandler([](QWidget *widget, bool active) {
        static_cast<PersonCard *>(widget)->avatar()->setImageActive(active);
    });
    QString error;
    m_appliedSearch = m_queries.resolve(currentQuery(), error);
    m_lazyArea->setLoader([this](int, int pageSize) { return loadCardPage(pageSize); });
    updateCount(std::move(error));
}

void PersonPage::buildUi()
{
    auto *root = new QVBoxLayout(this);
    root->setContentsMargins(0, 0, 0, 0);
    root->setSpacing(0);

    auto *filterBar = new QWidget(this);
    filterBar->setObjectName(QStringLiteral("PersonFilterBar"));
    filterBar->setAttribute(Qt::WA_StyledBackground);
    filterBar->setSizePolicy(QSizePolicy::Preferred, QSizePolicy::Fixed);
    auto *filters = new QHBoxLayout(filterBar);
    filters->setContentsMargins(Spacing::M, 0, Spacing::M, Spacing::XS);
    filters->setSpacing(Spacing::ControlGap);

    filters->addWidget(new DesignLabel(m_kind == PersonKind::Actress ? QCoreApplication::translate("Darkeye", "女优")
                                                                     : QCoreApplication::translate("Darkeye", "男优"),
                                       filterBar), 0, Qt::AlignVCenter);
    m_nameInput = new CompleterLineEdit({}, filterBar);
    m_nameInput->setFixedWidth(140);
    filters->addWidget(m_nameInput, 0, Qt::AlignVCenter);

    if (m_kind == PersonKind::Actress) {
        m_cupSelector = new DesignComboBox(filterBar);
        m_cupSelector->setProperty("compactFilter", true);
        m_cupSelector->addItem(QString());
        m_cupSelector->addItems(m_repository.cupOptions());
        filters->addWidget(new DesignLabel(QCoreApplication::translate("Darkeye", "罩杯"), filterBar), 0, Qt::AlignVCenter);
        filters->addWidget(m_cupSelector, 0, Qt::AlignVCenter);
    }

    // Keep secondary actions in one trailing group.  The Python pages place
    // refresh, reset and result information at the right edge of this bar.
    auto *trailingControls = new QWidget(filterBar);
    auto *trailingLayout = new QHBoxLayout(trailingControls);
    trailingLayout->setContentsMargins(0, 0, 0, 0);
    trailingLayout->setSpacing(Spacing::ControlGap);

    auto *refreshButton =
        new RotateButton(QStringLiteral("refresh_cw"), &m_themeService, trailingControls);
    refreshButton->setIconPixelSize(24);
    refreshButton->setButtonPixelSize(24);
    refreshButton->setToolTip(QCoreApplication::translate("Darkeye", "刷新人物"));
    auto *clearButton =
        new ShakeButton(QStringLiteral("eraser"), &m_themeService, trailingControls);
    clearButton->setIconPixelSize(24);
    clearButton->setButtonPixelSize(24);
    clearButton->setToolTip(QCoreApplication::translate("Darkeye", "清空筛选"));

    m_countLabel = new DesignLabel({}, trailingControls);
    m_countLabel->setFixedWidth(100);
    filters->addStretch();
    trailingLayout->addWidget(refreshButton, 0, Qt::AlignVCenter);
    trailingLayout->addWidget(clearButton, 0, Qt::AlignVCenter);
    trailingLayout->addWidget(m_countLabel, 0, Qt::AlignVCenter);

    if (m_kind == PersonKind::Actress) {
        m_scopeSelector = new DesignComboBox(trailingControls);
        m_scopeSelector->setProperty("compactFilter", true);
        m_scopeSelector->addItem(QCoreApplication::translate("Darkeye", "公共库范围"), false);
        m_scopeSelector->addItem(QCoreApplication::translate("Darkeye", "收藏库范围"), true);
        trailingLayout->addWidget(m_scopeSelector, 0, Qt::AlignVCenter);
    }

    m_sortSelector = new DesignComboBox(trailingControls);
    m_sortSelector->setProperty("compactFilter", true);
    m_sortSelector->addItem(QCoreApplication::translate("Darkeye", "随机顺序"), static_cast<int>(PersonSortOrder::Random));
    m_sortSelector->addItem(QCoreApplication::translate("Darkeye", "添加顺序"),
                            static_cast<int>(PersonSortOrder::CreatedAscending));
    m_sortSelector->addItem(QCoreApplication::translate("Darkeye", "添加逆序"),
                            static_cast<int>(PersonSortOrder::CreatedDescending));
    m_sortSelector->addItem(QCoreApplication::translate("Darkeye", "公共库出演次数降序"),
                            static_cast<int>(PersonSortOrder::PublicWorkCountDescending));
    m_sortSelector->addItem(QCoreApplication::translate("Darkeye", "公共库出演次数升序"),
                            static_cast<int>(PersonSortOrder::PublicWorkCountAscending));
    m_sortSelector->addItem(QCoreApplication::translate("Darkeye", "私库出演次数降序"),
                            static_cast<int>(PersonSortOrder::PrivateWorkCountDescending));
    m_sortSelector->addItem(QCoreApplication::translate("Darkeye", "私库出演次数升序"),
                            static_cast<int>(PersonSortOrder::PrivateWorkCountAscending));
    if (m_kind == PersonKind::Actress)
    {
        m_sortSelector->addItem(QCoreApplication::translate("Darkeye", "年龄顺序"),
                                static_cast<int>(PersonSortOrder::BirthdayAscending));
        m_sortSelector->addItem(QCoreApplication::translate("Darkeye", "年龄逆序"),
                                static_cast<int>(PersonSortOrder::BirthdayDescending));
        m_sortSelector->addItem(QCoreApplication::translate("Darkeye", "出道顺序"),
                                static_cast<int>(PersonSortOrder::DebutAscending));
        m_sortSelector->addItem(QCoreApplication::translate("Darkeye", "出道逆序"),
                                static_cast<int>(PersonSortOrder::DebutDescending));
        m_sortSelector->addItem(QCoreApplication::translate("Darkeye", "身高顺序"),
                                static_cast<int>(PersonSortOrder::HeightAscending));
        m_sortSelector->addItem(QCoreApplication::translate("Darkeye", "身高逆序"),
                                static_cast<int>(PersonSortOrder::HeightDescending));
        m_sortSelector->addItem(QCoreApplication::translate("Darkeye", "罩杯顺序"),
                                static_cast<int>(PersonSortOrder::CupAscending));
        m_sortSelector->addItem(QCoreApplication::translate("Darkeye", "罩杯逆序"),
                                static_cast<int>(PersonSortOrder::CupDescending));
        m_sortSelector->addItem(QCoreApplication::translate("Darkeye", "腰臀比顺序"),
                                static_cast<int>(PersonSortOrder::WaistHipRatioAscending));
        m_sortSelector->addItem(QCoreApplication::translate("Darkeye", "腰臀比逆序"),
                                static_cast<int>(PersonSortOrder::WaistHipRatioDescending));
    }
    else
    {
        m_sortSelector->addItem(QCoreApplication::translate("Darkeye", "封面优先"),
                                static_cast<int>(PersonSortOrder::ImageFirst));
    }
    m_sortSelector->setCurrentIndex(
        m_sortSelector->findData(static_cast<int>(PersonSortOrder::CreatedDescending)));
    m_sortSelector->setFixedWidth(qMax(118, m_sortSelector->sizeHint().width()));
    trailingLayout->addWidget(m_sortSelector, 0, Qt::AlignVCenter);
    filters->addWidget(trailingControls, 0, Qt::AlignRight | Qt::AlignVCenter);
    auto *filterScroll = new PersonFilterScrollArea(this);
    filterScroll->viewport()->setObjectName(QStringLiteral("PersonFilterViewport"));
    filterScroll->setWidget(filterBar);
    root->addWidget(filterScroll);

    m_downloadSeedButton = new DesignButton(
        QCoreApplication::translate("Darkeye", "下载初始人物资料"), this);
    root->addWidget(m_downloadSeedButton, 0, Qt::AlignHCenter);
    connect(m_downloadSeedButton, &QPushButton::clicked, this, &PersonPage::initialPeopleDownloadRequested);

    m_lazyArea = new LazyScrollArea(150, this);
    root->addWidget(m_lazyArea, 1);

    m_filterTimer = new QTimer(this);
    m_filterTimer->setSingleShot(true);
    m_filterTimer->setInterval(50);
    connect(m_filterTimer, &QTimer::timeout, this, &PersonPage::applyFilters);
    connect(m_nameInput, &CompleterLineEdit::textChanged, m_filterTimer,
            qOverload<>(&QTimer::start));
    if (m_kind == PersonKind::Actress) {
        connect(m_cupSelector, &QComboBox::currentIndexChanged, m_filterTimer,
                qOverload<>(&QTimer::start));
        connect(m_scopeSelector, &QComboBox::currentIndexChanged, m_filterTimer,
                qOverload<>(&QTimer::start));
    }
    connect(m_sortSelector, &QComboBox::currentIndexChanged, this,
            [this] { m_filterTimer->start(); });
    connect(refreshButton, &QPushButton::clicked, this, &PersonPage::refresh);
    connect(clearButton, &QPushButton::clicked, this, &PersonPage::clearFilters);
}

QPixmap PersonPage::grabLoadedCards()
{
    if (!m_lazyArea || m_loadedPersonIds.isEmpty()) return {};
    auto *content = m_lazyArea->widget();
    content->layout()->activate();
    QRect bounds;
    for (auto *card : content->findChildren<PersonCard *>(QString{}, Qt::FindDirectChildrenOnly))
        bounds |= card->geometry();
    if (bounds.isEmpty()) return {};

    return OctImage::grabWithAvatars(*content, QRect(0, 0, content->width(), bounds.bottom() + 1));
}

void PersonPage::scrollByStep(int direction)
{
    if (m_lazyArea) m_lazyArea->scrollByStep(direction);
}

void PersonPage::refresh()
{
    if (!isInitialized()) {
        initialize();
        return;
    }

    if (!updateMembership()) {
        if (m_appliedSearch && (!m_appliedSearch->name.isEmpty() || !m_appliedSearch->cup.isEmpty())) {
            applyFilters();
            return;
        }
        refreshCards();
        return;
    }

    const auto order = static_cast<PersonSortOrder>(m_sortSelector->currentData().toInt());
    if (order == PersonSortOrder::Random)
    {
        m_randomSeed = QRandomGenerator::global()->generate();
        m_randomSeed2 = QRandomGenerator::global()->generate();
    }
    applyFilters();
}

void PersonPage::refreshWorkCounts(bool publicWorksChanged)
{
    if (!m_appliedSearch) return;
    const auto order = m_appliedSearch->sortOrder;
    if (sortsByPrivateWorkCount(order)
        || (publicWorksChanged && (order == PersonSortOrder::PublicWorkCountAscending
                                  || order == PersonSortOrder::PublicWorkCountDescending)))
        applyFilters();
}

void PersonPage::refreshCards()
{
    const auto cards = m_lazyArea->findChildren<PersonCard *>();
    if (cards.isEmpty()) return;

    PersonSearch search;
    search.kind = m_kind;
    search.interfaceLocale = settings::activeInterfaceLocale();
    search.restrictToIncludedIds = true;
    QHash<qint64, PersonCard *> cardsById;
    for (auto *card : cards) {
        search.includedIds.append(card->personId());
        cardsById.insert(card->personId(), card);
    }
    const auto people = m_queries.page(search, search.includedIds.size(), 0);
    for (const auto &person : people)
        cardsById.value(person.id)->updateData(person.id, person.name, person.imagePath);
}

bool PersonPage::updateMembership()
{
    m_downloadSeedButton->setVisible(DatabaseManager::peopleLibraryEmpty(m_publicDatabase));
    // Compare the full sets so that active filters do not hide additions or removals.
    PersonQuery query;
    query.filters.kind = m_kind;
    bool changed = false;
    if (auto ids = m_queries.matchingIds(query.filters)) {
        changed = m_personIds && *m_personIds != *ids;
        if (!m_personIds || changed) {
            const QStringList suggestions = m_repository.nameSuggestions(m_kind);
            m_nameInput->setLoader([suggestions] { return suggestions; });
            if (m_cupSelector && changed) {
                const QSignalBlocker blocker(m_cupSelector);
                const QString selected = m_cupSelector->currentText();
                m_cupSelector->clear();
                m_cupSelector->addItem(QString());
                m_cupSelector->addItems(m_repository.cupOptions());
                m_cupSelector->setCurrentIndex(qMax(0, m_cupSelector->findText(selected)));
            }
        }
        m_personIds = std::move(ids);
    }

    if (m_kind == PersonKind::Actress) {
        query.scope = PersonQueryScope::Favorites;
        QString error;
        if (const auto favorites = m_queries.resolve(query, error)) {
            QSet<qint64> ids(favorites->includedIds.cbegin(), favorites->includedIds.cend());
            changed |= m_favoriteIds && *m_favoriteIds != ids;
            m_favoriteIds = std::move(ids);
        }
    }
    return changed;
}

PersonKind PersonPage::kind() const noexcept
{
    return m_kind;
}

QSet<qint64> PersonPage::filteredPersonIds()
{
    initialize();
    if (!m_appliedSearch) return {};
    if (!m_filteredPersonIds)
        m_filteredPersonIds = m_queries.matchingIds(*m_appliedSearch);
    return m_filteredPersonIds.value_or(QSet<qint64>{});
}

QSet<qint64> PersonPage::relatedWorkIds()
{
    return m_queries.relatedWorkIds(m_kind, filteredPersonIds());
}

void PersonPage::applyFilters()
{
    m_filterTimer->stop();
    QString error;
    m_appliedSearch = m_queries.resolve(currentQuery(), error);
    m_filteredPersonIds.reset();
    m_loadedPersonIds.clear();
    m_lazyArea->reset();
    updateCount(std::move(error));
    emit filteredPeopleChanged();
}

void PersonPage::clearFilters()
{
    m_nameInput->clear();
    if (m_kind == PersonKind::Actress) {
        m_cupSelector->setCurrentIndex(0);
        m_scopeSelector->setCurrentIndex(0);
    }
    m_sortSelector->setCurrentIndex(
        m_sortSelector->findData(static_cast<int>(PersonSortOrder::CreatedDescending)));
    applyFilters();
}

void PersonPage::updateCount(QString error)
{
    const auto total = m_appliedSearch ? m_queries.count(*m_appliedSearch, &error) : std::nullopt;
    if (!total.has_value())
    {
        m_countLabel->setText(QCoreApplication::translate("Darkeye", "查询失败"));
        if (!error.isEmpty()) Toast::showError(this, error, &m_themeService);
        return;
    }
    m_countLabel->setText(QCoreApplication::translate("Darkeye", "过滤总数:%1").arg(*total));
}

PersonQuery PersonPage::currentQuery() const
{
    PersonQuery query;
    auto &search = query.filters;
    search.interfaceLocale = settings::activeInterfaceLocale();
    search.kind = m_kind;
    search.name = m_nameInput->text();
    search.cup = m_kind == PersonKind::Actress ? m_cupSelector->currentText() : QString();
    search.sortOrder = static_cast<PersonSortOrder>(m_sortSelector->currentData().toInt());
    search.randomSeed = m_randomSeed;
    search.randomSeed2 = m_randomSeed2;
    if (m_scopeSelector && m_scopeSelector->currentData().toBool())
        query.scope = PersonQueryScope::Favorites;
    return query;
}

QList<QWidget *> PersonPage::loadCardPage(int pageSize)
{
    if (!m_appliedSearch) return {};
    PersonSearch search = *m_appliedSearch;
    if (!m_loadedPersonIds.isEmpty()) {
        // Keep existing cards in place even if an edit changed their sort order.
        PersonCriteria shown;
        shown.includedIds = m_loadedPersonIds;
        shown.restrictToIncludedIds = true;
        search.condition = PersonCondition{PersonCondition::Group{
            PersonCondition::Group::Operation::None, {PersonCondition{shown}}}};
    }
    QString errorMessage;
    const auto people = m_queries.page(search, pageSize, 0, &errorMessage);
    if (!errorMessage.isEmpty())
    {
        Toast::showError(this, errorMessage, &m_themeService);
        return {};
    }
    QList<QWidget *> cards;
    cards.reserve(people.size());
    for (const PersonSummary &person : people)
    {
        m_loadedPersonIds.append(person.id);
        auto *card = new PersonCard(person.id, person.name, person.imagePath,
                                    m_imageDirectory, nullptr, true, Qt::AlignTop);
        if (m_kind == PersonKind::Actress) {
            // Open the detail on release without activating the list on press.
            card->avatar()->setProperty("skipPaneActivationOnMouseFocus", true);
            card->avatar()->setFocusPolicy(Qt::ClickFocus);
        }
        connect(card, &PersonCard::activated, this,
                [this, card](qint64 personId) {
                    emit detailRequested(m_kind, personId, card->name());
                });
        connect(card, &PersonCard::editRequested, this,
                [this](qint64 personId) { emit editRequested(m_kind, personId); });
        cards.append(card);
    }
    return cards;
}

} // namespace darkeye
