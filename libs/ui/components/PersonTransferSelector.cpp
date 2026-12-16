#include "ui/components/PersonTransferSelector.h"
#include "darkeye_ui/theme/Spacing.h"

#include "darkeye_ui/components/DesignButton.h"
#include "darkeye_ui/components/DesignInput.h"
#include "darkeye_ui/components/DesignLabel.h"
#include "darkeye_ui/components/IconButton.h"
#include "darkeye_ui/components/OctImage.h"
#include "darkeye_ui/components/TokenViews.h"
#include "darkeye_ui/components/VerticalText.h"
#include "darkeye_ui/layouts/VerticalTextLayout.h"
#include "darkeye_ui/theme/ChamferPath.h"
#include "darkeye_ui/theme/ThemeService.h"

#include <QApplication>
#include <QCache>
#include <QCoreApplication>
#include <QHelpEvent>
#include <QHBoxLayout>
#include <QImageReader>
#include <QKeyEvent>
#include <QMenu>
#include <QMouseEvent>
#include <QPainter>
#include <QScreen>
#include <QScrollBar>
#include <QSet>
#include <QShortcut>
#include <QStyledItemDelegate>
#include <QVBoxLayout>

#include <algorithm>

namespace darkeye
{
namespace
{

constexpr int kImagePathRole = Qt::UserRole + 1;
constexpr int kMatchedNameRole = Qt::UserRole + 2;
constexpr int kAvatarSize = 32;

class PersonSelectionChip final : public QWidget
{
public:
    static constexpr int borderWidth = 1;

    PersonSelectionChip(ThemeService *themes, QWidget *parent)
        : QWidget(parent), m_themes(themes)
    {
        setObjectName(QStringLiteral("PersonSelectionChip"));
        if (m_themes)
            connect(m_themes, &ThemeService::themeChanged, this, [this] { update(); });
    }

protected:
    void paintEvent(QPaintEvent *) override
    {
        const auto tokens = m_themes ? m_themes->currentTokens() : ThemeService::tokens(ThemeId::Light);
        const auto inner = QRectF(rect()).adjusted(borderWidth, borderWidth, -borderWidth, -borderWidth);
        const auto outline = chamferPath(inner, regularOctagonCut(inner.width()));
        QPainter painter(this);
        painter.setRenderHint(QPainter::Antialiasing);
        // Keep the border outside the contour shared with the avatar.
        painter.strokePath(outline, QPen(QColor(tokens.borderControl), 2 * borderWidth, Qt::SolidLine,
                                        Qt::SquareCap, Qt::MiterJoin));
        painter.fillPath(outline, QColor(tokens.inputBackground));
    }

private:
    ThemeService *m_themes;
};

class PersonPickerPopup final : public QWidget
{
public:
    PersonPickerPopup(QWidget *parent, ThemeService *themes)
        : QWidget(parent, Qt::Tool | Qt::FramelessWindowHint), m_themes(themes)
    {
        setObjectName(QStringLiteral("PersonPickerPopup"));
        setAttribute(Qt::WA_TranslucentBackground);
        if (m_themes)
            connect(m_themes, &ThemeService::themeChanged, this, [this] { update(); });
    }

protected:
    void paintEvent(QPaintEvent *) override
    {
        const auto tokens = m_themes ? m_themes->currentTokens() : ThemeService::tokens(ThemeId::Light);
        constexpr int borderWidth = ThemeTokens::defaultBorderWidth;
        constexpr qreal inset = borderWidth / 2.0;
        const auto outline = chamferPath(QRectF(rect()).adjusted(inset, inset, -inset, -inset));
        QPainter painter(this);
        painter.setRenderHint(QPainter::Antialiasing);
        painter.setBrush(QColor(tokens.pageBackground));
        painter.setPen(QPen(QColor(tokens.borderControl), borderWidth));
        painter.drawPath(outline);
    }

private:
    ThemeService *m_themes;
};

class PersonResultDelegate final : public QStyledItemDelegate
{
public:
    using QStyledItemDelegate::QStyledItemDelegate;

    void clearThumbnails() { m_thumbnails.clear(); }

    QSize sizeHint(const QStyleOptionViewItem &, const QModelIndex &) const override
    {
        return {160, 44};
    }

    void paint(QPainter *painter, const QStyleOptionViewItem &option,
               const QModelIndex &index) const override
    {
        QStyleOptionViewItem row(option);
        initStyleOption(&row, index);
        const QString name = row.text;
        const QString matchedName = index.data(kMatchedNameRole).toString();
        row.text.clear();
        row.widget->style()->drawControl(QStyle::CE_ItemViewItem, &row, painter, row.widget);

        const QRect avatar(row.rect.left() + 8, row.rect.center().y() - kAvatarSize / 2,
                           kAvatarSize, kAvatarSize);
        const auto thumbnail = portrait(index.data(kImagePathRole).toString(),
                                        painter->device()->devicePixelRatioF());
        painter->save();
        painter->setRenderHint(QPainter::Antialiasing);
        QPainterPath clip;
        clip.addRoundedRect(avatar, 7, 7);
        painter->setClipPath(clip, Qt::IntersectClip);
        painter->drawPixmap(avatar, thumbnail);
        painter->restore();

        const QPalette::ColorGroup group = row.state.testFlag(QStyle::State_Enabled)
            ? QPalette::Normal : QPalette::Disabled;
        const auto color = row.palette.color(group, row.state.testFlag(QStyle::State_Selected)
                                                   ? QPalette::HighlightedText : QPalette::Text);
        const QRect text = row.rect.adjusted(kAvatarSize + 16, 0, -8, 0);
        painter->save();
        painter->setFont(row.font);
        painter->setPen(color);
        if (matchedName.isEmpty()) {
            painter->drawText(text, Qt::AlignVCenter, row.fontMetrics.elidedText(name, Qt::ElideRight, text.width()));
        } else {
            const int lineHeight = row.fontMetrics.height();
            const QRect title(text.x(), text.center().y() - lineHeight, text.width(), lineHeight);
            painter->drawText(title, Qt::AlignVCenter, row.fontMetrics.elidedText(name, Qt::ElideRight, text.width()));
            painter->setOpacity(0.75);
            painter->drawText(title.translated(0, lineHeight), Qt::AlignVCenter,
                              row.fontMetrics.elidedText(matchedName, Qt::ElideRight, text.width()));
        }
        painter->restore();
    }

private:
    static QPixmap loadThumbnail(const QString &path, int pixels)
    {
        QImageReader reader(path);
        reader.setAutoTransform(true);
        if (reader.size().isValid())
            reader.setScaledSize(reader.size().scaled(pixels, pixels, Qt::KeepAspectRatioByExpanding));
        const QImage image = reader.read();
        if (image.isNull())
            return {};
        const int side = qMin(image.width(), image.height());
        return QPixmap::fromImage(image.copy((image.width() - side) / 2, (image.height() - side) / 2,
                                             side, side).scaled(pixels, pixels, Qt::IgnoreAspectRatio,
                                                                Qt::SmoothTransformation));
    }

    QPixmap portrait(const QString &path, qreal dpr) const
    {
        const int pixels = qCeil(kAvatarSize * dpr);
        const QString key = QString::number(pixels) + QLatin1Char(':') + path;
        if (const auto *cached = m_thumbnails.object(key))
            return *cached;
        QPixmap pixmap;
        if (!path.isEmpty())
            pixmap = loadThumbnail(path, pixels);
        if (pixmap.isNull())
            pixmap = path.isEmpty() ? loadThumbnail(QStringLiteral(":/icons/anonymous.jpg"), pixels)
                                    : portrait({}, dpr);
        m_thumbnails.insert(key, new QPixmap(pixmap));
        return pixmap;
    }

    mutable QCache<QString, QPixmap> m_thumbnails{256};
};

} // namespace

PersonTransferSelector::PersonTransferSelector(QString personLabel, QWidget *parent,
                                               ThemeService *themes)
    : QWidget(parent), m_themes(themes),
      m_addLabel(QCoreApplication::translate("Darkeye", "添加%1").arg(personLabel))
{
    auto *layout = new QVBoxLayout(this);
    layout->setContentsMargins(0, 0, 0, 0);

    m_picker = new PersonPickerPopup(this, m_themes);
    auto *pickerLayout = new QVBoxLayout(m_picker);
    pickerLayout->setContentsMargins(Spacing::ControlPadding);
    pickerLayout->setSpacing(Spacing::XS);
    auto *searchRow = new QHBoxLayout;
    searchRow->setSpacing(Spacing::XS);
    m_search = new DesignLineEdit(m_picker);
    m_search->setPlaceholderText(QCoreApplication::translate("Darkeye", "搜索姓名或别名"));
    m_search->setAccessibleName(m_search->placeholderText());
    m_search->setClearButtonEnabled(true);
    auto *add = new DesignButton(QCoreApplication::translate("Darkeye", "新建人物"), m_picker);
    add->setToolTip(QCoreApplication::translate("Darkeye", "添加%1并选择").arg(personLabel));
    searchRow->addWidget(m_search, 1);
    searchRow->addWidget(add);
    pickerLayout->addLayout(searchRow);

    m_available = new TokenListWidget(m_picker);
    m_available->setProperty("personSelectorList", true);
    m_available->setItemDelegate(new PersonResultDelegate(m_available));
    m_available->setUniformItemSizes(true);
    m_available->setVerticalScrollMode(QAbstractItemView::ScrollPerPixel);
    m_available->setMinimumHeight(48);
    pickerLayout->addWidget(m_available, 1);
    m_emptyResults = new DesignLabel({}, QStringLiteral("muted"), m_available->viewport());
    m_emptyResults->setAlignment(Qt::AlignCenter);
    auto *emptyLayout = new QVBoxLayout(m_available->viewport());
    emptyLayout->addWidget(m_emptyResults);

    m_selected = new TokenListWidget(this);
    m_selected->setProperty("personSelectedList", true);
    m_selected->setProperty("personSelectorList", true);
    m_selected->setViewMode(QListView::IconMode);
    m_selected->setMovement(QListView::Static);
    m_selected->setResizeMode(QListView::Adjust);
    m_selected->setSelectionMode(QAbstractItemView::NoSelection);
    m_selected->setHorizontalScrollBarPolicy(Qt::ScrollBarAlwaysOff);
    m_selected->setVerticalScrollMode(QAbstractItemView::ScrollPerPixel);
    m_selected->setSpacing(Spacing::XS);
    m_selected->setMinimumHeight(47);
    layout->addWidget(m_selected, 1);

    m_portrait = new OctImage({}, {}, 150, true, this);
    m_portrait->setWindowFlags(Qt::ToolTip | Qt::FramelessWindowHint | Qt::WindowTransparentForInput);
    m_portrait->setAttribute(Qt::WA_ShowWithoutActivating);
    m_portrait->setAttribute(Qt::WA_TransparentForMouseEvents);
    m_portrait->setObjectName(QStringLiteral("PersonSelectorPortrait"));
    for (auto *list : {m_available, m_selected}) {
        list->setMouseTracking(true);
        list->viewport()->installEventFilter(this);
        connect(list->verticalScrollBar(), &QScrollBar::valueChanged, m_portrait, &QWidget::hide);
    }

    m_available->setContextMenuPolicy(Qt::CustomContextMenu);
    connect(m_available, &QWidget::customContextMenuRequested, this, [this](const QPoint &pos) {
        const auto *item = m_available->itemAt(pos);
        if (item)
            showPersonMenu(item->data(Qt::UserRole).toLongLong(), m_available->viewport()->mapToGlobal(pos));
    });
    m_search->installEventFilter(this);
    m_available->installEventFilter(this);
    auto *escape = new QShortcut(QKeySequence(Qt::Key_Escape), m_picker);
    escape->setContext(Qt::WidgetWithChildrenShortcut);
    connect(escape, &QShortcut::activated, this, [this] {
        hidePicker();
        m_addButton->setFocus();
    });
    m_picker->installEventFilter(this);
    connect(m_search, &QLineEdit::textChanged, this, &PersonTransferSelector::rebuildAvailable);
    connect(m_search, &QLineEdit::returnPressed, this, &PersonTransferSelector::chooseCurrent);
    connect(m_available, &QListWidget::itemClicked, this, [this](QListWidgetItem *item) {
        selectId(item->data(Qt::UserRole).toLongLong());
    });
    connect(add, &QPushButton::clicked, this, [this] {
        hidePicker();
        emit addRequested();
    });

    rebuildAvailable();
    rebuildSelected();
}

void PersonTransferSelector::openPicker()
{
    m_portrait->hide();
    const QRect anchor(m_addButton->mapToGlobal(QPoint()), m_addButton->size());
    const QRect bounds = m_addButton->screen()->availableGeometry();
    constexpr int gap = 4;
    const QSize desired(qMin(qBound(320, m_selected->width(), 420), bounds.width()),
                        qMin(284, bounds.height()));
    int top = anchor.bottom() + 1 + gap;
    if (top + desired.height() > bounds.bottom() + 1)
        top = anchor.top() - gap - desired.height();
    m_picker->setGeometry(qBound(bounds.left(), anchor.left(), bounds.right() - desired.width() + 1),
                          qBound(bounds.top(), top, bounds.bottom() - desired.height() + 1),
                          desired.width(), desired.height());
    m_search->clear();
    m_available->setCurrentRow(-1);
    m_available->scrollToTop();
    m_picker->show();
    m_picker->raise();
    m_picker->activateWindow();
    m_search->setFocus(Qt::PopupFocusReason);
    // A Qt::Popup window is never activated natively on Windows, so its text
    // fields cannot attach to the system IME.  Use a focusable tool window and
    // dismiss it ourselves when the user clicks outside of it.
    if (!m_appFilterInstalled) {
        qApp->installEventFilter(this);
        m_appFilterInstalled = true;
    }
}

void PersonTransferSelector::hidePicker()
{
    if (m_appFilterInstalled) {
        qApp->removeEventFilter(this);
        m_appFilterInstalled = false;
    }
    m_picker->hide();
    m_portrait->hide();
}

void PersonTransferSelector::hideEvent(QHideEvent *event)
{
    hidePicker();
    QWidget::hideEvent(event);
}

void PersonTransferSelector::setOptions(const QList<IdLabelOption> &options)
{
    m_options = options;
    static_cast<PersonResultDelegate *>(m_available->itemDelegate())->clearThumbnails();
    QSet<qint64> available;
    for (const auto &option : m_options) available.insert(option.id);
    m_selectedIds.removeIf([&available](qint64 id) { return !available.contains(id); });
    rebuildAvailable();
    rebuildSelected();
}

QList<qint64> PersonTransferSelector::selectedIds() const { return m_selectedIds; }

void PersonTransferSelector::setModified(bool modified)
{
    m_selected->setProperty("addWorkModified", modified);
    m_selected->style()->unpolish(m_selected);
    m_selected->style()->polish(m_selected);
    m_selected->update();
}

void PersonTransferSelector::setSelectedIds(const QList<qint64> &ids)
{
    QSet<qint64> available;
    for (const auto &option : m_options) available.insert(option.id);
    QList<qint64> selected;
    for (qint64 id : ids) if (available.contains(id) && !selected.contains(id)) selected.append(id);
    m_picker->hide();
    m_selectedIds = selected;
    rebuildAvailable();
    rebuildSelected();
}

void PersonTransferSelector::selectId(qint64 id)
{
    if (id <= 0 || m_selectedIds.contains(id)) return;
    const auto found = std::find_if(m_options.cbegin(), m_options.cend(),
                                   [id](const IdLabelOption &item) { return item.id == id; });
    if (found == m_options.cend()) return;
    const bool pickedFromPopup = m_picker->isVisible();
    m_picker->hide();
    m_selectedIds.append(id);
    for (int row = 0; row < m_available->count(); ++row) {
        if (m_available->item(row)->data(Qt::UserRole).toLongLong() == id) {
            delete m_available->takeItem(row);
            break;
        }
    }
    updateEmptyResults();
    rebuildSelected();
    if (pickedFromPopup) {
        m_selected->scrollToItem(m_selected->item(m_selected->count() - 1));
        m_addButton->setFocus(Qt::PopupFocusReason);
    }
    emit selectionChanged();
}

void PersonTransferSelector::clearSelection()
{
    const bool hadSelection = !m_selectedIds.isEmpty();
    if (hadSelection)
        setSelectedIds({});
    m_search->clear();
    m_picker->hide();
    if (hadSelection)
        emit selectionChanged();
}

void PersonTransferSelector::rebuildAvailable()
{
    const QString query = m_search->text().trimmed();
    m_portrait->hide();
    m_available->clear();
    const QSet<qint64> selected(m_selectedIds.cbegin(), m_selectedIds.cend());
    for (const auto &option : m_options) {
        if (selected.contains(option.id)) continue;
        const QString label = optionText(option);
        QString matchedName;
        if (!query.isEmpty() && !label.contains(query, Qt::CaseInsensitive)) {
            const auto match = std::find_if(option.alternateNames.cbegin(), option.alternateNames.cend(),
                [&query](const QString &name) { return name.contains(query, Qt::CaseInsensitive); });
            if (match == option.alternateNames.cend())
                continue;
            matchedName = *match;
        }
        auto *item = new QListWidgetItem(label, m_available);
        item->setData(Qt::UserRole, option.id);
        item->setData(kImagePathRole, option.imagePath);
        item->setData(kMatchedNameRole, matchedName);
        if (!matchedName.isEmpty())
            item->setData(Qt::AccessibleTextRole, QStringLiteral("%1 (%2)").arg(label, matchedName));
    }
    updateEmptyResults();
}

void PersonTransferSelector::updateEmptyResults()
{
    m_emptyResults->setText(m_search->text().trimmed().isEmpty()
        ? QCoreApplication::translate("Darkeye", "暂无可选人物")
        : QCoreApplication::translate("Darkeye", "没有匹配的人物"));
    m_emptyResults->setVisible(m_available->count() == 0);
}

void PersonTransferSelector::rebuildSelected()
{
    m_portrait->hide();
    m_selected->clear();
    for (qint64 id : m_selectedIds) {
        const auto found = std::find_if(m_options.cbegin(), m_options.cend(),
                                        [id](const IdLabelOption &item) { return item.id == id; });
        if (found == m_options.cend()) continue;
        const QString name = optionText(*found);
        auto *item = new QListWidgetItem(name, m_selected);
        item->setData(Qt::UserRole, id);
        auto *chip = new PersonSelectionChip(m_themes, m_selected->viewport());
        auto *column = new QVBoxLayout(chip);
        constexpr int border = PersonSelectionChip::borderWidth;
        column->setContentsMargins(border, border, border, 6);
        column->setSpacing(Spacing::XS);
        auto *label = new VerticalTextLabel(name, {}, m_themes, chip);
        label->setFont(chip->font());
        label->ensurePolished();
        const auto metrics = label->fontMetrics();
        const VerticalTextLayout textLayout(metrics, metrics.height() * 0.05, metrics.height() * 0.1);
        const QSize textSize = textLayout.calculateSize(label->text(), 0);
        label->setFixedSize(textSize);
        label->setAttribute(Qt::WA_TransparentForMouseEvents);
        const int avatarSize = qMax(kAvatarSize, textSize.width() + 4);
        auto *avatar = new OctImage(found->imagePath, {}, avatarSize, false, chip);
        avatar->setAttribute(Qt::WA_TransparentForMouseEvents);
        auto *remove = new IconButton(QStringLiteral("x"), m_themes, chip);
        remove->setObjectName(QStringLiteral("PersonSelectionRemove"));
        remove->setButtonPixelSize(22);
        remove->setIconPixelSize(13);
        remove->setAccessibleName(QCoreApplication::translate("Darkeye", "移除%1").arg(name));
        chip->setAccessibleName(name);
        remove->setToolTip(remove->accessibleName());
        column->addWidget(avatar, 0, Qt::AlignHCenter);
        column->addWidget(label, 0, Qt::AlignHCenter);
        column->addWidget(remove, 0, Qt::AlignHCenter);
        chip->setFixedSize(column->sizeHint());
        chip->setProperty("personImagePath", found->imagePath);
        chip->setMouseTracking(true);
        chip->installEventFilter(this);
        chip->setContextMenuPolicy(Qt::CustomContextMenu);
        connect(chip, &QWidget::customContextMenuRequested, this, [this, chip, id](const QPoint &pos) {
            showPersonMenu(id, chip->mapToGlobal(pos));
        });
        connect(remove, &QPushButton::clicked, this, [this, id] { removeId(id); });
        item->setSizeHint(chip->size());
        m_selected->setItemWidget(item, chip);
    }
    auto *addItem = new QListWidgetItem(m_selected);
    m_addButton = new DesignButton(QStringLiteral("+"), m_selected->viewport());
    m_addButton->setObjectName(QStringLiteral("PersonPickerAddButton"));
    m_addButton->setAccessibleName(m_addLabel);
    m_addButton->setToolTip(m_addLabel);
    m_addButton->setFixedSize(30, 30);
    m_addButton->setCursor(Qt::PointingHandCursor);
    addItem->setSizeHint(m_addButton->size());
    m_selected->setItemWidget(addItem, m_addButton);
    connect(m_addButton, &QPushButton::clicked, this, &PersonTransferSelector::openPicker);
}

void PersonTransferSelector::chooseCurrent()
{
    const auto *item = m_available->currentItem();
    if (!item)
        item = m_available->item(0);
    if (item)
        selectId(item->data(Qt::UserRole).toLongLong());
}

void PersonTransferSelector::removeId(qint64 id)
{
    const auto row = m_selectedIds.indexOf(id);
    if (row < 0)
        return;

    auto *chip = m_selected->itemWidget(m_selected->item(row));
    if (chip && chip->isAncestorOf(QApplication::focusWidget()))
        m_selected->setFocus(Qt::OtherFocusReason);

    m_selectedIds.removeAt(row);
    delete m_selected->takeItem(row);
    rebuildAvailable();
    emit selectionChanged();
}

bool PersonTransferSelector::eventFilter(QObject *watched, QEvent *event)
{
    if (m_appFilterInstalled && event->type() == QEvent::MouseButtonPress) {
        const auto *mouse = static_cast<QMouseEvent *>(event);
        if (watched->isWidgetType()) {
            const QPoint global = mouse->globalPosition().toPoint();
            const QRect pickerRect(m_picker->mapToGlobal(QPoint()), m_picker->size());
            const QRect addRect(m_addButton->mapToGlobal(QPoint()), m_addButton->size());
            if (m_picker->isVisible() && !pickerRect.contains(global) && !addRect.contains(global))
                hidePicker();
        }
    }
    if (m_appFilterInstalled && watched == m_picker && event->type() == QEvent::WindowDeactivate)
        hidePicker();
    if (event->type() == QEvent::KeyPress) {
        const auto *key = static_cast<QKeyEvent *>(event);
        if (watched == m_search && key->key() == Qt::Key_Down && m_available->count() > 0) {
            if (!m_available->currentItem())
                m_available->setCurrentRow(0);
            m_available->setFocus();
            return true;
        }
        if (watched == m_available && (key->key() == Qt::Key_Return || key->key() == Qt::Key_Enter)) {
            chooseCurrent();
            return true;
        }
    }
    if (event->type() == QEvent::ToolTip) {
        if (watched == m_available->viewport()) {
            const auto *help = static_cast<QHelpEvent *>(event);
            if (auto *item = m_available->itemAt(help->pos())) {
                const QRect rect = m_available->visualItemRect(item);
                showPortrait(item->data(kImagePathRole).toString(),
                             {m_available->viewport()->mapToGlobal(rect.topLeft()), rect.size()});
            }
            return true;
        }
        const auto imagePath = watched->property("personImagePath");
        if (imagePath.isValid()) {
            auto *chip = static_cast<QWidget *>(watched);
            showPortrait(imagePath.toString(), {chip->mapToGlobal(QPoint()), chip->size()});
            return true;
        }
    }
    if (event->type() == QEvent::MouseMove) {
        const auto *mouse = static_cast<QMouseEvent *>(event);
        if (m_portrait->isVisible() && !m_portraitAnchor.contains(mouse->globalPosition().toPoint()))
            m_portrait->hide();
    }
    if (event->type() == QEvent::Leave
        || event->type() == QEvent::MouseButtonPress || event->type() == QEvent::Hide)
        m_portrait->hide();
    if (watched == m_picker && event->type() == QEvent::Hide && m_appFilterInstalled) {
        qApp->removeEventFilter(this);
        m_appFilterInstalled = false;
    }
    return QWidget::eventFilter(watched, event);
}

void PersonTransferSelector::showPortrait(const QString &imagePath, const QRect &anchor)
{
    if (m_portrait->isVisible() && m_portraitAnchor == anchor)
        return;

    m_portraitAnchor = anchor;
    m_portrait->updateImage(imagePath);
    constexpr int gap = 8;
    QPoint position(anchor.right() + 1 + gap, anchor.center().y() - m_portrait->height() / 2);
    if (auto *display = screen()) {
        const QRect bounds = display->availableGeometry();
        if (position.x() + m_portrait->width() > bounds.right() + 1)
            position.setX(anchor.left() - gap - m_portrait->width());
        position.setX(qBound(bounds.left(), position.x(),
                            qMax(bounds.left(), bounds.right() - m_portrait->width() + 1)));
        position.setY(qBound(bounds.top(), position.y(),
                            qMax(bounds.top(), bounds.bottom() - m_portrait->height() + 1)));
    }
    m_portrait->move(position);
    m_portrait->show();
}

void PersonTransferSelector::showPersonMenu(qint64 id, const QPoint &position)
{
    m_portrait->hide();
    QMenu menu(this);
    auto *detail = menu.addAction(QCoreApplication::translate("Darkeye", "查看详情"));
    auto *edit = menu.addAction(QCoreApplication::translate("Darkeye", "编辑资料"));
    const auto *action = menu.exec(position);
    if (action == detail) emit detailRequested(id);
    else if (action == edit) emit editRequested(id);
}

QString PersonTransferSelector::optionText(const IdLabelOption &option) const
{
    return option.group.isEmpty() ? option.label
                                  : QStringLiteral("%1（%2）").arg(option.label, option.group);
}

} // namespace darkeye
