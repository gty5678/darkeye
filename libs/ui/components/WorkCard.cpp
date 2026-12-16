#include "utils/MediaUtils.h"
#include "darkeye_ui/theme/Spacing.h"
#include "ui/components/WorkCard.h"

#include "ui/components/AsyncImageLabel.h"
#include "ui/components/ClickableLabel.h"
#include "darkeye_ui/components/DesignLabel.h"

#include "settings/Settings.h"

#include <QCoreApplication>
#include <QEvent>
#include <QFocusEvent>
#include <QFontMetrics>
#include <QTextBoundaryFinder>
#include <QKeyEvent>
#include <QLabel>
#include <QLayout>
#include <QMouseEvent>
#include <QPainter>
#include <QPainterPath>
#include <QScrollArea>
#include <QTextLayout>
#include <QTimer>
#include <QVBoxLayout>

namespace {

constexpr int cardCut(int width) { return qRound(width * 0.15); }

QColor cardColor(int tagId)
{
    switch (tagId) {
    case 1:
        return QColor(QStringLiteral("#80B0F8"));
    case 2:
        return QColor(QStringLiteral("#FFA475"));
    case 3:
        return QColor(QStringLiteral("#FFEB28"));
    default:
        return QColor(Qt::transparent);
    }
}

QString twoLineTitle(const QString &title, const QFont &font, int width)
{
    const QString text = title.simplified();
    QTextLayout layout(text, font);
    QTextOption option;
    option.setWrapMode(QTextOption::WrapAtWordBoundaryOrAnywhere);
    layout.setTextOption(option);
    layout.beginLayout();

    auto firstLine = layout.createLine();
    if (!firstLine.isValid()) {
        layout.endLayout();
        return text;
    }
    firstLine.setLineWidth(width);
    auto secondStart = firstLine.textLength();
    layout.endLayout();
    // A fallback glyph can extend beyond the layout's line break. Measure
    // the final strings with the same metrics as the label.
    const QFontMetrics metrics(font);
    QTextBoundaryFinder boundaries(QTextBoundaryFinder::Grapheme, text);
    boundaries.setPosition(secondStart);
    while (secondStart > 0 && metrics.horizontalAdvance(text.left(secondStart).trimmed()) > width)
        secondStart = boundaries.toPreviousBoundary();
    if (secondStart == text.size())
        return text;

    const QString remaining = text.mid(secondStart);
    QString last = metrics.elidedText(remaining, Qt::ElideRight, width);
    for (int limit = width - 1; limit >= 0 && metrics.horizontalAdvance(last) > width; --limit)
        last = metrics.elidedText(remaining, Qt::ElideRight, limit);
    return text.left(secondStart).trimmed() + QLatin1Char('\n') + last;
}

} // namespace

namespace darkeye {

WorkCard::WorkCard(const WorkSummary &work, const QString &coverDirectory,
                   bool largeCoverView, QWidget *parent, bool deferCoverLoad)
    : QWidget(parent), m_workId(work.id), m_backgroundColor(cardColor(work.highlightTagId)),
      m_largeCoverView(largeCoverView)
{
    setObjectName(QStringLiteral("WorkCard"));
    setProperty("workId", work.id);
    setProperty("cardBackground", m_backgroundColor);
    const int cardWidth = largeCoverView ? 250 : 220;
    const int imageWidth = largeCoverView ? 240 : 210;
    const int imageHeight = largeCoverView ? 162 : (work.standard ? 300 : 120);
    setFixedWidth(cardWidth);
    setFocusPolicy(largeCoverView ? Qt::StrongFocus : Qt::NoFocus);
    const QString localizedTitle = work.titleForLocale(settings::activeInterfaceLocale());
    setAccessibleName(QStringLiteral("%1 %2").arg(work.serialNumber, localizedTitle));

    auto *layout = new QVBoxLayout(this);
    layout->setSpacing(largeCoverView ? Spacing::XS : Spacing::M);
    auto *serial = new ClickableLabel(work.serialNumber, false, this);
    serial->setObjectName(QStringLiteral("WorkCardSerialNumber"));
    serial->ensurePolished();
    serial->setAlignment(Qt::AlignCenter);
    if (largeCoverView) {
        layout->setContentsMargins(Spacing::ControlPadding);
        serial->setFixedSize(240, 22);
    } else {
        serial->setFixedWidth(imageWidth);
        // Keep the cover inside the chamfers even with a shorter system font.
        const int cut = cardCut(cardWidth);
        const int side = (cardWidth - imageWidth) / 2;
        const int top = qMax(10, cut - serial->sizeHint().height() - layout->spacing());
        layout->setContentsMargins(side, top, side, localizedTitle.isEmpty() ? cut : 20);
    }
    layout->addWidget(serial, 0, Qt::AlignHCenter);

    m_cover = new AsyncImageLabel(this);
    m_cover->setObjectName(QStringLiteral("WorkCardCover"));
    m_cover->setFixedSize(imageWidth, imageHeight);
    m_cover->setPlaceholderText(QCoreApplication::translate("Darkeye", "无封面"));
    m_cover->setDeferredLoading(deferCoverLoad);
    connect(m_cover, &AsyncImageLabel::imageLoaded, this,
            [this] { emit coverLoadFinished(); });
    connect(m_cover, &AsyncImageLabel::imageLoadFailed, this,
            [this] { emit coverLoadFinished(); });
    m_cover->setFitMode(largeCoverView ? ImageFitMode::Contain
                                       : (work.standard ? ImageFitMode::RightCover
                                                        : ImageFitMode::Contain));
    m_cover->setSource(utils::preferredCoverPath(coverDirectory, work.imageUrl, work.image2Url));
    m_cover->setCursor(Qt::PointingHandCursor);
    m_cover->installEventFilter(this);
    layout->addWidget(m_cover, 0, Qt::AlignCenter);

    auto *title = new DesignLabel(largeCoverView ? QString{} : localizedTitle, this);
    m_title = title;
    title->setObjectName(QStringLiteral("WorkCardTitle"));
    title->ensurePolished();
    title->setAlignment(Qt::AlignCenter);
    title->setFixedWidth(largeCoverView ? 240 : 210);
    if (largeCoverView) {
        title->setTextFormat(Qt::PlainText);
        title->setText(twoLineTitle(localizedTitle, title->font(), title->contentsRect().width()));
        title->setFixedHeight(50);
    } else {
        title->setWordWrap(true);
        title->setMaximumHeight(48);
        title->setAttribute(Qt::WA_TransparentForMouseEvents);
    }
    layout->addWidget(title);

    if (largeCoverView) {
        serial->installEventFilter(this);
        title->installEventFilter(this);
    }

    if (!largeCoverView) {
        const int titleHeight = localizedTitle.isEmpty() ? 0
            : QFontMetrics(title->font())
                  .boundingRect(QRect(0, 0, 210, 10000),
                                Qt::TextWordWrap | Qt::AlignCenter,
                                localizedTitle)
                  .height();
        title->setFixedHeight(titleHeight);
        title->setVisible(!localizedTitle.isEmpty());
    }
    setFixedHeight(layout->sizeHint().height());
}

qint64 WorkCard::workId() const noexcept
{
    return m_workId;
}

void WorkCard::setCoverActive(bool active)
{
    m_cover->setDeferredLoading(!active);
}

bool WorkCard::eventFilter(QObject *watched, QEvent *event)
{
    if (m_largeCoverView && event->type() == QEvent::MouseButtonPress) {
        setFocus(Qt::MouseFocusReason);
    }
    if (watched == m_cover
        && (event->type() == QEvent::ContextMenu
            || (event->type() == QEvent::MouseButtonPress
                && static_cast<QMouseEvent *>(event)->button() == Qt::RightButton))) {
        // Right-click releases request editing.  The associated press/context
        // events must stay on the cover instead of reaching controls below it.
        event->accept();
        return true;
    }
    if (watched == m_cover && event->type() == QEvent::MouseButtonRelease) {
        auto *mouseEvent = static_cast<QMouseEvent *>(event);
        if (mouseEvent->button() == Qt::LeftButton) {
            setFocus();
            emit activated(m_workId);
            return true;
        }
        if (mouseEvent->button() == Qt::RightButton) {
            // On Windows the context-menu event follows the release.  Defer
            // navigation exactly as the Python cover widget does, otherwise
            // that event lands on the newly displayed page.
            const qint64 workId = m_workId;
            QTimer::singleShot(0, this, [this, workId] { emit editRequested(workId); });
            return true;
        }
    }
    return QWidget::eventFilter(watched, event);
}

void WorkCard::focusInEvent(QFocusEvent *event)
{
    QWidget::focusInEvent(event);
    if (!m_largeCoverView) return;
    for (QWidget *ancestor = parentWidget(); ancestor != nullptr;
         ancestor = ancestor->parentWidget()) {
        if (auto *scrollArea = qobject_cast<QScrollArea *>(ancestor)) {
            scrollArea->ensureWidgetVisible(this, 24, 24);
            break;
        }
    }
}

void WorkCard::keyPressEvent(QKeyEvent *event)
{
    if (m_largeCoverView
        && (event->key() == Qt::Key_Left || event->key() == Qt::Key_Right)) {
        QWidget *container = parentWidget();
        QLayout *layout = container ? container->layout() : nullptr;
        QList<WorkCard *> cards;
        if (layout != nullptr) {
            for (int index = 0; index < layout->count(); ++index) {
                if (auto *card = qobject_cast<WorkCard *>(layout->itemAt(index)->widget()))
                    cards.append(card);
            }
        }
        const int current = cards.indexOf(this);
        const int next = current + (event->key() == Qt::Key_Left ? -1 : 1);
        if (current >= 0 && next >= 0 && next < cards.size())
            cards.at(next)->setFocus(Qt::TabFocusReason);
        event->accept();
        return;
    }
    if (event->key() == Qt::Key_Return || event->key() == Qt::Key_Enter
        || event->key() == Qt::Key_Space) {
        emit activated(m_workId);
        event->accept();
        return;
    }
    QWidget::keyPressEvent(event);
}

void WorkCard::paintEvent(QPaintEvent *event)
{
    QPainter painter(this);
    if (m_largeCoverView) {
        painter.fillRect(rect(), m_backgroundColor);
        painter.end();
        QWidget::paintEvent(event);
        return;
    }
    painter.setRenderHint(QPainter::Antialiasing);
    const qreal cut = cardCut(width());
    QPainterPath path;
    path.moveTo(cut, 0);
    path.lineTo(width() - cut, 0);
    path.lineTo(width(), cut);
    path.lineTo(width(), height() - cut);
    path.lineTo(width() - cut, height());
    path.lineTo(cut, height());
    path.lineTo(0, height() - cut);
    path.lineTo(0, cut);
    path.closeSubpath();
    painter.fillPath(path, m_backgroundColor);
    painter.end();
    QWidget::paintEvent(event);
}

} // namespace darkeye
