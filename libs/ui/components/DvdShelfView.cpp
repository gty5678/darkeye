#include "ui/components/DvdShelfView.h"
#include "darkeye_ui/theme/Spacing.h"
#include "ui/components/SceneEnvironment.h"

#include "app/Resources.h"
#include "database/SqliteConnection.h"
#include "database/repositories/PrivateRepository.h"
#include "database/repositories/WorkRepository.h"
#include "darkeye_ui/components/HeartSplash.h"
#include "darkeye_ui/components/ToastNotification.h"
#include "darkeye_ui/theme/IconProvider.h"
#include "darkeye_ui/theme/ThemeService.h"
#include "settings/Settings.h"
#include "ui/components/ExternalNavigation.h"
#include "ui/components/FanartStripWidget.h"
#include "utils/MediaUtils.h"

#include <QCoreApplication>
#include <QApplication>
#include <QAction>
#include <QClipboard>
#include <QColor>
#include <QCursor>
#include <QDialog>
#include <QDir>
#include "settings/Paths.h"
#include <QFile>
#include <QFileInfo>
#include <QMenu>
#include <QMessageBox>
#include <QMetaObject>
#include <QTimer>
#include <QUrl>
#include <QVBoxLayout>
#include <QHBoxLayout>
#include <QContextMenuEvent>
#include <QKeyEvent>
#include <QMouseEvent>
#include <QWheelEvent>
#include <QScrollArea>
#include <QToolButton>
#include <QVariantAnimation>
#include <QJsonArray>
#include <QJsonDocument>
#include "darkeye_ui/layouts/FlowLayout.h"
#include <QTextLayout>
#include <QFontMetricsF>
#include <QScrollBar>
#include <QStyle>
#include <QPainter>
#include <QPainterPath>
#include "services/media/SpineThumbnail.h"
#include <QElapsedTimer>
#include <QCache>
#include <QThreadPool>
#include <atomic>
#include <QSlider>
#include <QSignalBlocker>
#include <QLabel>
#include "dvd_scene/DvdSceneWidget.h"
#include "dvd_scene/DvdModelAsset.h"
#include "motion/Motion.h"
#include <QtMath>

#include <algorithm>
#include <cmath>
#include <memory>
#include <optional>

namespace darkeye
{

namespace
{

constexpr qreal dvdSpacing = 0.0145;
constexpr qreal dvdHalfWidth = 0.0067071;

// The title is part of the front cover. A text click should not depend on
// which triangle the renderer picks beneath the overlay. Drags still belong
// to the scene, so replay the press when the gesture becomes a drag.
class CoverTitle final : public QLabel
{
public:
    CoverTitle(const QString &text, QWidget *parent, dvd_scene::DvdSceneWidget &scene)
        : QLabel(text, parent), m_scene(scene) {}

protected:
    void mousePressEvent(QMouseEvent *event) override
    {
        if (event->button() != Qt::LeftButton) return QLabel::mousePressEvent(event);
        m_press = event->globalPosition();
        event->accept();
    }

    void mouseMoveEvent(QMouseEvent *event) override
    {
        if (!m_press || !(event->buttons() & Qt::LeftButton)) return QLabel::mouseMoveEvent(event);
        if ((event->globalPosition() - *m_press).manhattanLength() <= 5) return;
        auto *canvas = m_scene.renderWidget();
        QMouseEvent press(QEvent::MouseButtonPress, canvas->mapFromGlobal(*m_press),
                          *m_press, Qt::LeftButton, event->buttons(), event->modifiers());
        m_press.reset();
        QApplication::sendEvent(canvas, &press);
        event->ignore();
    }

    void mouseReleaseEvent(QMouseEvent *event) override
    {
        if (!m_press || event->button() != Qt::LeftButton) return QLabel::mouseReleaseEvent(event);
        const auto start = *m_press;
        m_press.reset();
        event->accept();
        if (rect().contains(event->pos()) && (event->globalPosition() - start).manhattanLength() <= 5
            && m_scene.isFullyExpanded())
            m_scene.toggleOpen();
    }

private:
    dvd_scene::DvdSceneWidget &m_scene;
    std::optional<QPointF> m_press;
};

// Spine favorite button: keeps the QToolButton contract (icon styling, hover
// background, tests) and overlays the same red splash as HeartLabel when a
// work is added to favorites.
class CoverFavoriteButton final : public QToolButton
{
public:
    explicit CoverFavoriteButton(QWidget *parent = nullptr) : QToolButton(parent)
    {
        m_splashAnimation = new QVariantAnimation(this);
        m_splashAnimation->setObjectName(QStringLiteral("ShelfCoverFavoriteSplash"));
        m_splashAnimation->setDuration(460);
        m_splashAnimation->setStartValue(0.0);
        m_splashAnimation->setEndValue(1.0);
        connect(m_splashAnimation, &QVariantAnimation::valueChanged, this,
                [this](const QVariant &value) {
                    m_splashProgress = value.toReal();
                    update();
                });
        connect(m_splashAnimation, &QVariantAnimation::finished, this, [this] {
            m_splashProgress = 0.0;
            update();
        });
        connect(&motion::Motion::instance(), &motion::Motion::levelChanged, this,
                [this](motion::MotionLevel) { cancelSplash(); });
    }

    void playSplash()
    {
        m_splashAnimation->stop();
        m_splashProgress = 0.0;
        if (!motion::Motion::isFull()) {
            update();
            return;
        }
        m_splashAnimation->start();
        update();
    }

    void cancelSplash()
    {
        if (m_splashAnimation->state() == QAbstractAnimation::Stopped
            && m_splashProgress == 0.0)
            return;
        m_splashAnimation->stop();
        m_splashProgress = 0.0;
        update();
    }

protected:
    void paintEvent(QPaintEvent *event) override
    {
        QToolButton::paintEvent(event);
        if (m_splashProgress <= 0.0 || m_splashProgress >= 1.0) return;
        const QSizeF icon = iconSize();
        const QSizeF visual(icon.width() * 24.0 / 32.0,
                            icon.height() * 26.0 / 32.0);
        const QPointF center = rect().center();
        const QPointF heartsCenter(center.x(),
                                   center.y() + icon.height() / 32.0);
        const QRectF heartBounds(heartsCenter.x() - visual.width() / 2.0,
                                 heartsCenter.y() - visual.height() / 2.0,
                                 visual.width(), visual.height());
        QPainter painter(this);
        painter.setRenderHint(QPainter::Antialiasing);
        HeartSplash::paint(painter, heartBounds, QRectF(rect()), m_splashProgress);
    }

private:
    QVariantAnimation *m_splashAnimation = nullptr;
    qreal m_splashProgress = 0.0;
};

struct SpineSample
{
    QRect rect;
    QString cover;
    QString alternate;
};

struct CachedSpine
{
    QDateTime modified;
    qint64 fileSize;
    QImage image;
};

class ShelfOverview final : public QSlider
{
public:
    ShelfOverview(DvdShelfView *view, dvd_scene::DvdSceneWidget *scene)
        : QSlider(Qt::Horizontal, view), m_view(view), m_scene(scene)
    {
        setAccessibleName(QCoreApplication::translate("Darkeye", "全局收藏导航"));
        m_pool.setMaxThreadCount(1);
        m_resizeTimer.setSingleShot(true);
        connect(&m_resizeTimer, &QTimer::timeout, this, [this] {
            m_dirty = true;
            update();
        });
        setFocusPolicy(Qt::StrongFocus);
        setFixedHeight(48);
        setAttribute(Qt::WA_LayoutUsesWidgetRect);
        setSizePolicy(QSizePolicy::Preferred, QSizePolicy::Fixed);
        setProperty("stripReady", false);
    }

    ~ShelfOverview() override
    {
        ++m_generation;
        m_pool.clear();
        m_pool.waitForDone();
    }

    void invalidateStrip()
    {
        m_resizeTimer.stop();
        ++m_generation;
        m_pool.clear();
        m_strip = {};
        setProperty("stripReady", false);
        m_dirty = true;
        update();
    }

    void setAccentColor(const QColor &color)
    {
        m_accentColor = color;
        setProperty("accentColor", color);
        update();
    }

    QSize sizeHint() const override
    {
        return {qMin(QWIDGETSIZE_MAX, qRound(stripLength() / dvdSpacing * (spineWidth() + 1))), height()};
    }

    QSize minimumSizeHint() const override { return {0, height()}; }

protected:
    void paintEvent(QPaintEvent *) override
    {
        QPainter painter(this);
        painter.setRenderHint(QPainter::Antialiasing);
        QPainterPath panel;
        panel.addRoundedRect(QRectF(rect()), 5, 5);
        painter.setClipPath(panel);
        QColor background = palette().base().color();
        background.setAlpha(210);
        painter.fillPath(panel, background);
        if (m_dirty) requestStrip();
        painter.setRenderHint(QPainter::SmoothPixmapTransform, m_strip.size() != size());
        painter.drawImage(rect(), m_strip);
        const QColor accent = m_accentColor.isValid() ? m_accentColor : palette().highlight().color();
        QColor tint = accent;
        painter.setPen(QPen(accent, 2));
        tint.setAlpha(48);
        painter.setBrush(tint);
        painter.drawRect(viewportFrame());
        painter.setBrush(Qt::NoBrush);
        if (hasFocus()) {
            painter.setPen(accent);
            painter.drawRect(rect().adjusted(0, 0, -1, -1));
        }
    }

    void resizeEvent(QResizeEvent *event) override
    {
        QSlider::resizeEvent(event);
        // Keep the current strip visible while the parent is being resized.
        ++m_generation;
        m_pool.clear();
        m_dirty = m_strip.isNull();
        if (!m_dirty) m_resizeTimer.start(100);
    }

    void changeEvent(QEvent *event) override
    {
        QSlider::changeEvent(event);
        if (event->type() == QEvent::PaletteChange)
            invalidateStrip();
    }

    void mousePressEvent(QMouseEvent *event) override
    {
        if (event->button() != Qt::LeftButton) {
            event->ignore();
            return;
        }
        const qreal x = event->position().x();
        if (viewportFrame().contains(event->position()))
            m_dragOffset = value() - indexAt(x);
        else {
            m_dragOffset = 0;
            setValue(indexAt(x));
        }
    }

    void mouseMoveEvent(QMouseEvent *event) override
    {
        if (event->buttons() & Qt::LeftButton)
            setValue(indexAt(event->position().x()) + m_dragOffset);
    }

    void mouseReleaseEvent(QMouseEvent *event) override
    {
        // Native move events may be coalesced before the button is released.
        if (event->button() == Qt::LeftButton)
            setValue(indexAt(event->position().x()) + m_dragOffset);
        else
            QSlider::mouseReleaseEvent(event);
    }

private:
    double stripLength() const
    {
        if (maximum() >= m_scene->itemCount()) return (maximum()+1)*dvdSpacing;
        const auto size=m_scene->items()[maximum()].caseSize;
        return m_scene->offsetAt(maximum()) + dvdSpacing + dvd_scene::extraMillimeters(size)*0.0005;
    }

    int spineWidth() const
    {
        // The standard DVD sleeve has a 114 x 1468 spine.
        return qMax(2, qRound((height() - 6) * 114.0 / 1468));
    }

    // Only the single strip worker touches this cache, including file metadata checks.
    QImage thumbnail(const QString &path)
    {
        if (path.isEmpty()) return {};
        const QFileInfo file(path);
        const QDateTime modified = file.lastModified();
        const qint64 bytes = file.size();
        const auto *cached = m_thumbnails.object(path);
        if (cached && cached->modified == modified && cached->fileSize == bytes)
            return cached->image;

        const QImage spine = loadSpineThumbnail(path, m_cacheDirectory);
        if (!spine.isNull()) m_prepared.insert(path);
        const int cost = int(spine.sizeInBytes()) + 128 + path.size() * int(sizeof(QChar));
        m_thumbnails.insert(path, new CachedSpine{modified, bytes, spine}, cost);
        return spine;
    }

    void requestStrip()
    {
        m_dirty = false;
        const auto &items = m_scene->items();
        const int sw = spineWidth();
        const bool full=width() >= sizeHint().width();
        const int columns = full ? int(m_view->displayedWorks().size()) : width() / (sw + 1);
        if (!columns) return;
        QList<SpineSample> samples;
        samples.reserve(columns);
        for (int column = 0; column < columns; ++column) {
            const qreal center = (column + 0.5) * width() / columns;
            const int index = full ? column : indexAt(center);
            if (index >= items.size()) continue;
            const auto &item = items[index];
            const double scale=width()/stripLength();
            const double extra=dvd_scene::extraMillimeters(item.caseSize)*0.001;
            const double x=full ? (m_scene->offsetAt(index)+dvdSpacing*0.5)*scale : center;
            const int pixels=full ? qMax(1,qRound((dvdSpacing+extra)*scale)-1) : sw;
            samples.append({QRect(qFloor(x - pixels * 0.5), 3, pixels, height() - 6),
                            item.alternateCoverPath, item.coverPath});
        }
        const auto placeholder = palette().color(QPalette::Active, QPalette::Mid);
        const bool initialLoad = m_strip.isNull();
        QImage strip(size(), QImage::Format_ARGB32_Premultiplied);
        strip.fill(Qt::transparent);
        {
            QPainter painter(&strip);
            for (const auto &sample : samples) painter.fillRect(sample.rect, placeholder);
        }
        if (initialLoad) m_strip = strip;
        const auto generation = m_generation.load();
        m_pool.start([this, generation, samples = std::move(samples), items,
                      initialLoad, strip = std::move(strip)]() mutable {
            // Update in batches so a cold collection appears progressively.
            QElapsedTimer batch;
            batch.start();
            for (const auto &sample : samples) {
                if (generation != m_generation.load()) return;
                QImage image = thumbnail(sample.cover);
                if (image.isNull()) image = thumbnail(sample.alternate);
                if (!image.isNull()) {
                    QPainter painter(&strip);
                    painter.setRenderHint(QPainter::SmoothPixmapTransform);
                    painter.drawImage(sample.rect, image);
                }
                if (initialLoad && batch.elapsed() >= 50) {
                    publishStrip(generation, strip);
                    batch.restart();
                }
            }
            publishStrip(generation, strip);

            // Migrate existing collections after the visible strip is ready.
            for (const auto &item : items) {
                if (generation != m_generation.load()) return;
                for (const auto &path : {item.coverPath, item.alternateCoverPath}) {
                    if (!path.isEmpty() && !m_prepared.contains(path)) {
                        ensureSpineThumbnail(path, m_cacheDirectory);
                        m_prepared.insert(path);
                    }
                }
            }
        });
    }

    void publishStrip(quint64 generation, const QImage &strip)
    {
        QMetaObject::invokeMethod(this, [this, generation, strip] {
            if (generation == m_generation.load()) {
                m_strip = strip;
                setProperty("stripReady", !strip.isNull());
                update();
            }
        }, Qt::QueuedConnection);
    }

    QRectF viewportFrame() const
    {
        const auto camera = m_scene->renderWidget()->camera();
        const double halfWindow = camera.distance * qTan(qDegreesToRadians(camera.verticalFov * 0.5))
            * m_scene->width() / qMax(1, m_scene->height());
        const double scale = width() / stripLength();
        const double center = (m_scene->offsetAt(value()) + dvdSpacing*0.5) * scale;
        const double radius = qMax(4.0, halfWindow * scale);
        const double left = qMax(1.0, center - radius);
        const double right = qMin(width() - 1.0, center + radius);
        return QRectF(left, 1, right - left, height() - 2);
    }

    int indexAt(qreal x) const
    {
        const double offset=x * stripLength() / qMax(1, width()) - dvdSpacing*0.5;
        return qBound(0, m_scene->nearestIndex(float(offset)), maximum());
    }

    int m_dragOffset = 0;
    QCache<QString, CachedSpine> m_thumbnails{16 * 1024 * 1024};
    const QString m_cacheDirectory = spineThumbnailDirectory();
    QSet<QString> m_prepared;
    QThreadPool m_pool;
    QTimer m_resizeTimer;
    std::atomic<quint64> m_generation{0};
    QImage m_strip;
    QColor m_accentColor;
    bool m_dirty = true;
    DvdShelfView *m_view;
    dvd_scene::DvdSceneWidget *m_scene;
};

QColor readableTextColor(const QString &background)
{
    const QColor color(background);
    return color.isValid() && color.lightness() < 135 ? QColor(Qt::white) : QColor(Qt::black);
}

QString coverExcerpt(const QString &text,QFont font,int width,int lines)
{
    QString normalized=text;
    normalized.replace('\n',QChar::LineSeparator);
    QTextLayout layout(normalized,font);
    QTextOption option; option.setWrapMode(QTextOption::WrapAtWordBoundaryOrAnywhere);
    layout.setTextOption(option);
    layout.beginLayout();
    int lastStart=0,end=0;
    QString result;
    for(int i=0;i<lines;++i) {
        auto line=layout.createLine();
        if(!line.isValid()) break;
        line.setLineWidth(std::max(1,width));
        lastStart=line.textStart(); end=lastStart+line.textLength();
        if(i<lines-1) {
            auto part=normalized.mid(lastStart,line.textLength());
            while(part.endsWith(QChar::LineSeparator) || part.endsWith(' ')) part.chop(1);
            result+=part+QLatin1Char('\n');
        }
    }
    layout.endLayout();
    if(end>=normalized.size()) return text;
    return result+QFontMetricsF(font).elidedText(normalized.mid(lastStart).simplified(),Qt::ElideRight,width);
}

} // namespace

DvdShelfView::DvdShelfView(QSqlDatabase database, QSqlDatabase privateDatabase,
                           const QString &coverDirectory,
                           const QString &fanartDirectory, QWidget *parent)
    : QWidget(parent), m_database(std::move(database)), m_privateDatabase(std::move(privateDatabase)),
      m_coverDirectory(coverDirectory),
      m_fanartDirectory(fanartDirectory), m_scene(new dvd_scene::DvdSceneWidget(this))
{
    initializeResources();
    m_scene->configureShelfStreaming(QDir(settings::Paths().cacheDirectory()).filePath(QStringLiteral("dvd-spines-3d-v1")),
                                     motion::Motion::level());
    setObjectName(QStringLiteral("DvdShelfView"));
    auto *layout = new QVBoxLayout(this);
    layout->setSpacing(0);
    layout->setContentsMargins(0, 0, 0, 0);
    layout->addWidget(m_scene, 1);
    m_overview = new ShelfOverview(this, m_scene);
    m_overview->hide();
    connect(m_overview, &QSlider::valueChanged, this, [this](int index) {
        m_useInitialShelfOffset = false;
        m_returnShelfOffset.reset();
        m_scene->returnToShelf();
        m_scene->scrollToIndex(index);
    });
    connect(this, &DvdShelfView::shelfOffsetChanged, this, [this] {
        const QSignalBlocker blocker(m_overview);
        m_overview->setValue(m_scene->nearestIndex(m_shelfOffset));
    });
    m_scene->setObjectName(QStringLiteral("ShelfDvdScene"));
    m_scene->renderWidget()->installEventFilter(this);
    connect(&motion::Motion::instance(), &motion::Motion::levelChanged, m_scene,
            [this](motion::MotionLevel level) { m_scene->setMotionLevel(level); });
    connect(m_scene, &dvd_scene::DvdSceneWidget::expansionBlocked, this, [this] {
        ToastNotification::showMessage(window(), QCoreApplication::translate("Darkeye", "空间不足，无法展开 DVD，请加宽书架区域"),
                                       ToastNotification::Level::Info, 2500);
    });
    m_contextMenu = new QMenu(this);
    m_contextMenu->setObjectName(QStringLiteral("ShelfContextMenu"));
    const auto action = [this](const QString &text, const QString &name, auto handler) {
        auto *item = m_contextMenu->addAction(text);
        item->setObjectName(name);
        connect(item, &QAction::triggered, this, handler);
        return item;
    };
    m_openAction = action(QCoreApplication::translate("Darkeye", "开盒"), QStringLiteral("ShelfToggleOpen"), [this] { m_scene->toggleOpen(); });
    m_playAction = action(QCoreApplication::translate("Darkeye", "播放本地视频"), QStringLiteral("ShelfPlay"), [this] { on_cd_clicked(selectedIndex()); });
    connect(m_scene, &dvd_scene::DvdSceneWidget::discClicked, this, [this](const QString &id) {
        if (id == m_scene->selectedId()) on_cd_clicked(selectedIndex());
    });
    m_favoriteAction = action(QCoreApplication::translate("Darkeye", "收藏"), QStringLiteral("ShelfFavorite"), [this] { on_heart_clicked(selectedIndex()); });
    action(QCoreApplication::translate("Darkeye", "复制番号"), QStringLiteral("ShelfCopyCode"), [this] { copy_to_clipboard(m_code); });
    action(QCoreApplication::translate("Darkeye", "编辑"), QStringLiteral("ShelfEdit"), [this] { on_edit_clicked(selectedIndex()); });
    action(QCoreApplication::translate("Darkeye", "删除"), QStringLiteral("ShelfDelete"), [this] { on_delete_clicked(selectedIndex()); });
    action(QCoreApplication::translate("Darkeye", "放回书架（Esc）"), QStringLiteral("ShelfReturn"), [this] { m_scene->returnToShelf(); });
    m_contextMenu->addSeparator();
    m_contextMenu->addAction(m_scene->renderWidget()->statisticsAction());
    m_coverInfo=new QScrollArea(this);
    m_coverInfo->setObjectName(QStringLiteral("ShelfCoverInfo"));
    m_coverInfo->setWidgetResizable(false);
    m_coverInfo->setFrameShape(QFrame::NoFrame);
    m_coverInfo->setHorizontalScrollBarPolicy(Qt::ScrollBarAlwaysOff);
    m_coverInfo->setStyleSheet(QStringLiteral(
        "QScrollArea#ShelfCoverInfo { background:transparent;border:0; }"
        "QScrollArea#ShelfCoverInfo > QWidget { background:transparent; }"
        "QScrollArea#ShelfCoverInfo > QWidget > QWidget { background:transparent; }"
        "QScrollBar:vertical { background:transparent;width:8px;margin:8px 0; }"
        "QScrollBar::handle:vertical { background:#78808c;min-height:24px; }"
        "QScrollBar::add-line:vertical,QScrollBar::sub-line:vertical { height:0; }"
        "QScrollBar::add-page:vertical,QScrollBar::sub-page:vertical { background:transparent; }"));
    m_coverInfo->viewport()->setAutoFillBackground(false);
    m_coverInfo->viewport()->installEventFilter(this);
    m_coverInfo->hide();
    m_coverActions=new QWidget(this);
    m_coverActions->setObjectName("ShelfCoverActions");
    m_coverActions->setAutoFillBackground(false);
    m_coverActions->setStyleSheet("QWidget#ShelfCoverActions { background:transparent;border:0; }");
    auto *tools=new QVBoxLayout(m_coverActions);
    tools->setContentsMargins(0,0,0,0); tools->setSpacing(Spacing::ToolbarGap);
    const auto setupTool=[&](QToolButton *button,const QString &icon,const QString &tip,auto handler)->QToolButton* {
        button->setFixedSize(40,40); button->setIconSize(QSize(26,26));
        button->setIcon(IconProvider::builtIn(icon, button->iconSize(), QColor(QStringLiteral("#888888")),
                                            button->devicePixelRatioF()));
        button->setAccessibleName(tip);
        button->setToolTip(tip);
        button->setStyleSheet("QToolButton { background:transparent;border:0;border-radius:6px; } QToolButton:hover { background:rgba(255,255,255,100); }");
        connect(button,&QToolButton::clicked,this,handler); tools->addWidget(button); return button;
    };
    const auto tool=[&](const QString &name,const QString &icon,const QString &tip,auto handler) {
        auto *button=new QToolButton(m_coverActions); button->setObjectName(name);
        return setupTool(button,icon,tip,handler);
    };
    m_coverFavorite=setupTool(new CoverFavoriteButton(m_coverActions),"love_off",QCoreApplication::translate("Darkeye", "收藏"),[this]{on_heart_clicked(selectedIndex());});
    m_coverFavorite->setObjectName(QStringLiteral("ShelfCoverFavorite"));
    tool(QStringLiteral("ShelfExternalNavigation"), QStringLiteral("link"),
         QCoreApplication::translate("Darkeye", "外部导航"), [this] {
        auto *dialog = new QDialog(this, Qt::Popup);
        dialog->setAttribute(Qt::WA_DeleteOnClose);
        dialog->setWindowTitle(QCoreApplication::translate("Darkeye", "外部导航"));
        auto *layout = new QVBoxLayout(dialog);
        layout->addWidget(createExternalNavigation(dialog, [code = m_code.trimmed().toUpper()] { return code; }));
        dialog->resize(360, 320);
        dialog->show();
    });
    tool("ShelfCoverEdit","square_pen",QCoreApplication::translate("Darkeye", "编辑"),[this]{on_edit_clicked(selectedIndex());});
    tool("ShelfCoverDelete","trash_2",QCoreApplication::translate("Darkeye", "删除"),[this]{on_delete_clicked(selectedIndex());});
    m_coverActions->setFixedSize(tools->sizeHint()); m_coverActions->hide();
    const auto navigationButton = [this](const QString &name, const QString &icon,
                                         const QString &label, int step) {
        auto *button = new QToolButton(this);
        button->setObjectName(name);
        button->setFixedSize(36, 36);
        button->setIconSize(QSize(20, 20));
        const auto ratio = button->devicePixelRatioF();
        auto arrow = IconProvider::builtIn(icon, button->iconSize(), Qt::white, ratio);
        const auto disabledArrow = IconProvider::builtIn(icon, button->iconSize(), QColor(148, 152, 159), ratio);
        arrow.addPixmap(disabledArrow.pixmap(button->iconSize(), ratio), QIcon::Disabled);
        button->setIcon(arrow);
        button->setAccessibleName(label);
        button->setToolTip(label);
        button->setCursor(Qt::PointingHandCursor);
        button->setStyleSheet(QStringLiteral(
            "QToolButton { background:rgba(26,34,48,175); border:1px solid rgba(255,255,255,55);"
            "border-radius:18px; }"
            "QToolButton:enabled:hover, QToolButton:enabled:focus { background:rgba(26,34,48,230);"
            "border-color:rgba(255,255,255,155); }"
            "QToolButton:disabled { background:rgba(26,34,48,85); border-color:rgba(255,255,255,35); }"));
        connect(button, &QToolButton::clicked, this, [this, step] {
            navigateWorkHistory(step);
        });
        button->installEventFilter(this);
        button->setEnabled(false);
        button->hide();
        return button;
    };
    m_previousWork = navigationButton(QStringLiteral("ShelfPreviousWork"),
        QStringLiteral("chevron_left"), QCoreApplication::translate("Darkeye", "上一个查看的作品"), -1);
    m_nextWork = navigationButton(QStringLiteral("ShelfNextWork"),
        QStringLiteral("chevron_right"), QCoreApplication::translate("Darkeye", "下一个查看的作品"), 1);
    connect(this,&DvdShelfView::expandedWorkMetaChanged,this,[this] {
        const QVariantList signature{m_title,m_story,m_code,m_releaseDate,m_director,m_studio,
            m_label,m_series,m_makerId,m_labelId,m_seriesId,m_actresses,m_actors,m_tags};
        const auto key=QJsonDocument(QJsonArray::fromVariantList(signature)).toJson(QJsonDocument::Compact);
        if(key!=m_coverInfoSignature) {
            m_coverInfoSignature=key;
            const int previousWidth=m_fullWidthCoverSize.width();
            m_fullWidthCoverSize={};
            if(!m_scene->isFullyExpanded() || (m_code.isEmpty() && m_title.isEmpty()))
                updateCoverInfo(previousWidth>0?previousWidth:344,std::max(1,m_scene->height()));
        }
        layoutOverlays();
    });
    connect(m_scene,&dvd_scene::DvdSceneWidget::presentationChanged,this,&DvdShelfView::layoutOverlays);
    m_sceneError = new QLabel(this);
    m_sceneError->setObjectName(QStringLiteral("ShelfSceneError"));
    m_sceneError->setWordWrap(true);
    m_sceneError->hide();
    connect(m_scene, &dvd_scene::DvdSceneWidget::sceneError, this, [this](const QString &error) {
        auto *renderer = m_scene->renderWidget();
        const bool renderingError = renderer->lastError() == error;
        const auto showError = [this, error, renderingError] {
            m_sceneError->setProperty("renderingError", renderingError);
            m_sceneError->setText(error);
            m_sceneError->adjustSize();
            m_sceneError->show();
            m_sceneError->raise();
        };
        if (!renderingError) {
            showError();
            return;
        }
        // A transient failure during a native surface change or widget grab
        // can be followed immediately by a valid frame.
        renderer->update();
        QTimer::singleShot(250, this, [this, renderer, error, showError] {
            if (renderer->lastError() == error &&
                (m_sceneError->isHidden() || m_sceneError->property("renderingError").toBool()))
                showError();
        });
    });
    connect(m_scene->renderWidget(), &render3d::RhiSceneWidget::renderingRecovered,
            m_sceneError, [this] {
        if (m_sceneError->property("renderingError").toBool()) m_sceneError->hide();
    });
    connect(m_scene,&dvd_scene::DvdSceneWidget::coverWarning,this,[](const QString &message) {
        qWarning().noquote()<<"Shelf cover:"<<message;
    });
    connect(this, &DvdShelfView::expandedWorkMetaChanged, this, &DvdShelfView::updateActions);
    connect(this, &DvdShelfView::expandedWorkFavoritedChanged, this, &DvdShelfView::updateActions);
    connect(m_scene, &dvd_scene::DvdSceneWidget::selectionChanged, this, [this] {
        if (m_settingWorks) return;
        if (m_pendingHistoryIndex && m_workHistory[*m_pendingHistoryIndex] != currentWorkId())
            m_pendingHistoryIndex.reset();
        if (!m_temporaryWorks.isEmpty() && selectedIndex() < m_works.size())
            clearTemporaryWorks();
        if (m_scene->selectedId().isEmpty() && m_returnShelfOffset) {
            const qreal shelfOffset = *m_returnShelfOffset;
            m_returnShelfOffset.reset();
            m_scene->setShelfOffset(float(shelfOffset),true);
        }
        updateSelection();
        emit currentWorkChanged();
    });
    connect(m_scene, &dvd_scene::DvdSceneWidget::stateChanged, this, [this] {
        if(m_scene->state()==dvd_scene::DvdInteractionController::State::Focused
            && m_pendingOpen==m_scene->selectedId()) {
            m_pendingOpen.clear();
            if(!m_scene->isExpanded()) m_scene->toggleOpen();
        }
        updateSelection();
    });
    connect(m_scene, &dvd_scene::DvdSceneWidget::expandedChanged, this, [this] {
        if (!m_settingWorks) {
            recordOpenedWork();
            updateWorkNavigation();
        }
        updateSelection();
        if (!m_settingWorks) emit expandedWorkChanged();
    });
    connect(m_scene, &dvd_scene::DvdSceneWidget::shelfOffsetChanged, this, [this] {
        m_shelfOffset=m_scene->shelfOffset(); m_shelfTargetOffset=m_scene->shelfTargetOffset();
        emit shelfOffsetChanged(); emit shelfTargetOffsetChanged();
    });
    m_fanartContainer = new QWidget(this);
    m_fanartContainer->setObjectName(QStringLiteral("ShelfFanartOverlay"));
    auto *fanartLayout = new QVBoxLayout(m_fanartContainer);
    fanartLayout->setContentsMargins(Spacing::ControlPadding);
    m_fanartStrip = new FanartStripWidget(
        m_fanartDirectory, m_coverDirectory,
        QUrl(QStringLiteral("http://127.0.0.1:56790/api/v1/image")), m_fanartContainer);
    m_fanartStrip->setCanAdd(false);
    m_fanartStrip->setMode(FanartStripWidget::Mode::Display);
    m_fanartContainer->setStyleSheet(QStringLiteral(
        "QWidget { background:transparent; }"
        "QLabel { background:transparent;color:#354052; }"
        "QScrollBar:horizontal { background:transparent;height:6px;margin:0; }"
        "QScrollBar::handle:horizontal { background:rgba(53,64,82,110);min-width:24px; }"
        "QScrollBar::add-line:horizontal,QScrollBar::sub-line:horizontal { width:0; }"
        "QScrollBar::add-page:horizontal,QScrollBar::sub-page:horizontal { background:transparent; }"));
    for(auto *scroll:m_fanartStrip->findChildren<QScrollArea *>()) {
        scroll->setAutoFillBackground(false);
        scroll->viewport()->setAutoFillBackground(false);
        if(scroll->widget()) scroll->widget()->setAutoFillBackground(false);
    }
    fanartLayout->addWidget(m_fanartStrip);
    m_fanartContainer->hide();
    connect(m_fanartStrip, &FanartStripWidget::imageRejected, this, [this](const QString &error) {
        Toast::showError(window(), error);
    });
    render3d::GltfLoader loader;
    const auto model=dvd_scene::loadDvdModel(loader);
    if(!model || !m_scene->setModel(model.asset)) {
        m_sceneError->setText(QCoreApplication::translate("Darkeye", "DVD 模型载入失败：%1").arg(model.error));
        m_sceneError->show();
    }
    const auto environment = sceneEnvironment(ThemeId::Light);
    m_scene->renderWidget()->setEnvironment(environment);
    auto lighting=m_scene->renderWidget()->lighting();
    lighting.environmentBackground=lighting.imageBasedLighting=bool(environment);
    lighting.displayClearColor=!environment;
    // Keep contact shading without projecting the pulled-out case onto the shelf.
    lighting.shadows=false;
    lighting.ambientOcclusion=lighting.toneMapping=true;
    lighting.exposure=0.95f;
    m_scene->renderWidget()->setLighting(lighting);
}

void DvdShelfView::bindTheme(ThemeService &themes)
{
    auto *renderer = m_scene->renderWidget();
    auto *overview = static_cast<ShelfOverview *>(m_overview);
    const auto apply = [renderer, overview, &themes] {
        const auto tokens = themes.currentTokens();
        overview->setAccentColor(QColor(tokens.primary));
        renderer->setClearColor(QColor(tokens.pageBackground));
        const auto theme = themes.current();
        const auto environment = sceneEnvironment(theme);
        auto lighting = renderer->lighting();
        lighting.keyLightDirection.setX(
            std::copysign(lighting.keyLightDirection.x(), sceneKeyLightDirection(theme).x()));
        lighting.environmentBackground = lighting.imageBasedLighting = bool(environment);
        lighting.displayClearColor = !environment;
        renderer->setEnvironment(environment);
        renderer->setLighting(lighting);
    };
    apply();
    connect(&themes, &ThemeService::themeChanged, this, apply);
}

void DvdShelfView::setWorks(const QList<WorkSummary> &works, bool preserveView)
{
    const bool wasEmpty = m_scene->itemCount() == 0;
    const auto selectedId = currentWorkId();
    const bool wasExpanded = m_scene->isExpanded();
    const bool resultOrderChanged = m_works.size() != works.size()
        || !std::equal(m_works.cbegin(), m_works.cend(), works.cbegin(),
            [](const WorkSummary &a, const WorkSummary &b) { return a.id == b.id; });
    const bool temporarySelection = preserveView && selectedId > 0
        && std::any_of(m_temporaryWorks.cbegin(), m_temporaryWorks.cend(),
            [selectedId](const WorkSummary &work) { return work.id == selectedId; });
    m_settingWorks = true;
    m_temporaryWorks.clear();
    m_works = works;
    {
        const QSignalBlocker blocker(m_overview);
        m_overview->setRange(0, qMax(0, int(works.size()) - 1));
        m_overview->setValue(m_scene->nearestIndex(m_scene->shelfOffset()));
        m_overview->setVisible(works.size() > 1);
        positionOverview();
    }
    if (temporarySelection && std::none_of(works.cbegin(), works.cend(),
            [selectedId](const WorkSummary &work) { return work.id == selectedId; })) {
        if (const auto work = findShelfWork(selectedId)) m_temporaryWorks.append(*work);
    }
    const bool selectionRemoved = selectedId > 0 && selectedIndex() < 0;
    if (selectionRemoved) {
        m_returnShelfOffset.reset();
        m_pendingOpen.clear();
        m_pendingHistoryIndex.reset();
    }

    QList<dvd_scene::DvdItemViewModel> items;
    const int count = m_works.size() + m_temporaryWorks.size();
    items.reserve(count);
    for (int i = 0; i < count; ++i) items.append(sceneItem(*workAt(i), i));
    m_scene->setItems(std::move(items));
    positionOverview();
    static_cast<ShelfOverview *>(m_overview)->invalidateStrip();
    if (count == 0) m_useInitialShelfOffset = true;
    else if (!wasEmpty && resultOrderChanged) m_useInitialShelfOffset = false;
    if (wasEmpty && m_useInitialShelfOffset) updateInitialShelfOffset();
    m_settingWorks = false;
    updateWorkNavigation();
    updateSelection();
    if (selectedId != currentWorkId()) emit currentWorkChanged();
    if (wasExpanded != m_scene->isExpanded()) emit expandedWorkChanged();
}

dvd_scene::DvdItemViewModel DvdShelfView::sceneItem(const WorkSummary &work, int index) const
{
    const auto cover = utils::preferredCoverPath(m_coverDirectory, work.imageUrl, {});
    const auto alternate = utils::preferredCoverPath(m_coverDirectory, work.image2Url, {});
    const auto title = work.chineseTitle.isEmpty() ? work.serialNumber : work.chineseTitle;
    return {QString::number(work.id), cover, title, index, false, !work.videoUrl.trimmed().isEmpty(), alternate};
}

qreal DvdShelfView::initialShelfOffset() const
{
    if(m_works.isEmpty()) return 0;
    const auto camera=m_scene->renderWidget()->camera();
    const qreal visibleWidth=2.0*camera.distance*qTan(qDegreesToRadians(camera.verticalFov*0.5))
        *qreal(m_scene->width())/qMax(1,m_scene->height());
    return qMin(m_scene->offsetAt(int(m_works.size())-1)*0.5,qMax(qreal(0),visibleWidth*0.5-dvdHalfWidth));
}

void DvdShelfView::updateInitialShelfOffset()
{
    if(m_useInitialShelfOffset) m_scene->setShelfOffset(float(initialShelfOffset()),true);
    m_shelfOffset=m_scene->shelfOffset(); m_shelfTargetOffset=m_scene->shelfTargetOffset();
    emit shelfOffsetChanged(); emit shelfTargetOffsetChanged();
}

void DvdShelfView::setShelfOffset(qreal x)
{
    m_useInitialShelfOffset=false;
    m_scene->setShelfOffset(float(x));
}
const WorkSummary *DvdShelfView::workAt(int index) const
{
    if (index < 0) return nullptr;
    if (index < m_works.size()) return &m_works[index];
    index -= m_works.size();
    return index < m_temporaryWorks.size() ? &m_temporaryWorks[index] : nullptr;
}

qint64 DvdShelfView::workIdAt(int index) const
{
    const auto *work = workAt(index);
    return work ? work->id : 0;
}
int DvdShelfView::selectedIndex() const
{
    const auto id=currentWorkId();
    for(int i=0;i<m_works.size()+m_temporaryWorks.size();++i) if(workIdAt(i)==id) return i;
    return -1;
}
bool DvdShelfView::isReturningToShelf() const
{
    return m_scene->state() == dvd_scene::DvdInteractionController::State::Returning;
}

qint64 DvdShelfView::graphWorkId() const
{
    if (!m_pendingOpen.isEmpty() && m_pendingOpen == m_scene->selectedId())
        return currentWorkId();
    return focusedWorkId();
}

void DvdShelfView::updateSelection()
{
    if(m_settingWorks) return;
    const qint64 focusedWorkId = m_scene->state() == dvd_scene::DvdInteractionController::State::Focused
        ? currentWorkId() : 0;
    const bool returning = isReturningToShelf();
    const bool wasReturning = m_wasReturningToShelf;
    m_wasReturningToShelf = returning;
    const bool focusChanged = m_focusedWorkId != focusedWorkId;
    if (focusChanged) {
        m_focusedWorkId = focusedWorkId;
        emit focusedWorkChanged();
    }
    // Keep the work graph while the case closes and slides back into the shelf.
    if (!returning && (focusChanged || wasReturning)) emit graphContextChanged();
    const int index=selectedIndex();
    if(index<0) { m_pendingOpen.clear(); clearExpandedMeta(); hideOverlays(); return; }
    refresh_expanded_work_meta(index);
    updateActions(); layoutOverlays();
}
void DvdShelfView::updateActions()
{
    m_favoriteAction->setText(m_favorited?QCoreApplication::translate("Darkeye", "取消收藏"):QCoreApplication::translate("Darkeye", "收藏"));
    m_openAction->setText(m_scene->isExpanded()?QCoreApplication::translate("Darkeye", "合盒"):QCoreApplication::translate("Darkeye", "开盒"));
    m_openAction->setEnabled(m_scene->state()==dvd_scene::DvdInteractionController::State::Focused);
    m_playAction->setEnabled(m_hasLocalVideo);
    m_coverFavorite->setIcon(IconProvider::builtIn(
        m_favorited ? QStringLiteral("love_on") : QStringLiteral("love_off"),
        m_coverFavorite->iconSize(), {}, m_coverFavorite->devicePixelRatioF()));
    m_coverFavorite->setToolTip(m_favoriteAction->text());
    if (!m_favorited)
        static_cast<CoverFavoriteButton *>(m_coverFavorite)->cancelSplash();
}
QWidget *DvdShelfView::createCoverContent(int textWidth)
{
    auto *content=new QWidget(m_coverInfo->viewport());
    content->setObjectName("ShelfCoverContent");
    content->setStyleSheet(QStringLiteral(
        "QWidget#ShelfCoverContent, QWidget#ShelfCoverContent QWidget { background:transparent; }"
        "QLabel { color:#263140; background:transparent; border:0; font-size:14px; }"));
    auto *column=new QVBoxLayout(content);
    column->setContentsMargins(Spacing::ControlPadding); column->setSpacing(Spacing::ControlGap);
    column->setAlignment(Qt::AlignTop);
    auto titleFont=m_coverInfo->font(); titleFont.setPixelSize(18); titleFont.setBold(true);
    auto bodyFont=m_coverInfo->font(); bodyFont.setPixelSize(14); bodyFont.setBold(false);
    const auto label=[&](QLabel *widget,const QString &name,const QString &color=QStringLiteral("#263140")) {
        widget->setObjectName(name); widget->setTextFormat(Qt::PlainText);
        widget->setFont(bodyFont);
        widget->setWordWrap(true); widget->setStyleSheet(QStringLiteral("color:%1;").arg(color));
        column->addWidget(widget); return widget;
    };
    auto *title=label(new CoverTitle(coverExcerpt(m_title,titleFont,textWidth,2), content, *m_scene),"ShelfCoverTitle","#202938");
    title->setFont(titleFont); title->setStyleSheet("color:#202938;font-size:18px;font-weight:bold;");
    if(!m_story.isEmpty()) label(new QLabel(coverExcerpt(m_story,bodyFont,textWidth,6), content),"ShelfCoverStory");
    const auto button=[&](const QString &text,const QString &name,auto handler,const QString &background=QString()) {
        auto *widget=new QToolButton(content); widget->setText(text); widget->setObjectName(name);
        widget->setFont(bodyFont);
        widget->setToolTip(text);
        const QString &fill=background;
        widget->setStyleSheet(fill.isEmpty()
            ? QStringLiteral("QToolButton { color:#263140;background:transparent;border:0;padding:0;font-size:14px; } QToolButton:hover { text-decoration:underline; }")
            : QStringLiteral("QToolButton { color:%1;background:%2;border:1px solid transparent;border-radius:4px;padding:2px 4px;font-size:14px; } QToolButton:hover { border-color:#a0a8b8; }")
                .arg(readableTextColor(fill).name(),fill));
        const QFontMetricsF metrics(bodyFont);
        // Reserve the chip border in both states so hovering cannot elide the text.
        const int padding=fill.isEmpty()?0:6;
        widget->setFixedHeight(qCeil(metrics.height())+padding);
        widget->setFixedWidth(std::min(textWidth,qCeil(metrics.horizontalAdvance(text))+(fill.isEmpty()?0:2 * (Spacing::S + 1))));
        connect(widget,&QToolButton::clicked,this,handler); return widget;
    };
    const auto row=[&](const QString &prefix,QToolButton *value) {
        auto *line=new QHBoxLayout; line->setSpacing(Spacing::ControlGap); line->setContentsMargins(0,0,0,0);
        auto *caption=new QLabel(prefix,content); caption->setStyleSheet("color:#687080;");
        caption->setFont(bodyFont);
        value->setFixedWidth(std::min(value->width(),std::max(24,textWidth-caption->sizeHint().width() - Spacing::ControlGap)));
        line->addWidget(caption); line->addWidget(value); line->addStretch(); column->addLayout(line);
    };
    if(!m_code.isEmpty()) row(QCoreApplication::translate("Darkeye", "番号: "),button(m_code,"ShelfCode",[this]{copy_to_clipboard(m_code);}));
    if(!m_releaseDate.isEmpty()) label(new QLabel(QCoreApplication::translate("Darkeye", "发布日期: ")+m_releaseDate, content),"ShelfReleaseDate","#687080");
    const auto people=[&](const QVariantList &list,const QString &kind,const QString &caption,const QString &idKey,const QString &nameKey) {
        if(list.isEmpty()) return;
        auto *section=new QWidget(content); auto *stack=new QVBoxLayout(section);
        stack->setContentsMargins(0,0,0,0); stack->setSpacing(Spacing::ControlGap);
        auto *heading=new QLabel(caption,section); heading->setStyleSheet("color:#687080;"); stack->addWidget(heading);
        auto *chips=new QWidget(section); auto *flow=new FlowLayout(chips, 0, Spacing::XS);
        for(const auto &entry:list) {
            const auto person=entry.toMap(); const auto id=person.value(idKey).toLongLong();
            const auto background=kind=="tag"?person.value("color").toString():QStringLiteral("#ffffff");
            auto *chip=button(person.value(nameKey).toString(),kind+QString::number(id),[this,kind,id] {
                if(kind=="actress") on_actress_clicked(id);
                else if(kind=="actor") on_actor_clicked(id);
                else on_tag_clicked(id);
            },QColor(background).isValid()?background:QStringLiteral("#cccccc"));
            if(kind=="actress") {
                // Keep the current timeline source until clicked opens the actress page.
                chip->setProperty("skipPaneActivationOnMouseFocus",true);
                chip->setFocusPolicy(Qt::StrongFocus);
            }
            flow->addWidget(chip);
        }
        stack->addWidget(chips); column->addWidget(section);
    };
    people(m_actresses,"actress",QCoreApplication::translate("Darkeye", "女优"),"actress_id","actress_name");
    people(m_actors,"actor",QCoreApplication::translate("Darkeye", "男优"),"actor_id","actor_name");
    const auto reference = [&](const QString &prefix, const QString &text, const QString &name, auto handler) {
        if (text.isEmpty()) return;
        row(prefix, button(text, name, handler));
    };
    reference(QCoreApplication::translate("Darkeye", "导演: "), m_director, "ShelfDirector", [this] { on_director_clicked(); });
    reference(QCoreApplication::translate("Darkeye", "片商: "), m_studio, "ShelfMaker", [this] { on_studio_clicked(); });
    reference(QCoreApplication::translate("Darkeye", "厂牌: "), m_label, "ShelfLabel", [this] { on_label_clicked(); });
    reference(QCoreApplication::translate("Darkeye", "系列: "), m_series, "ShelfSeries", [this] { on_series_clicked(); });
    people(m_tags,"tag",QCoreApplication::translate("Darkeye", "作品标签"),"tag_id","tag_name");
    return content;
}

void DvdShelfView::updateCoverInfo(int width, int maxHeight)
{
    const auto measureHeight=[](QWidget *content,int contentWidth) {
        content->ensurePolished();
        const auto *layout=content->layout();
        return layout->hasHeightForWidth()
            ?layout->totalHeightForWidth(contentWidth):layout->sizeHint().height();
    };
    // Use a fresh full-width layout for the scrollbar decision. The displayed
    // layout may already have shortened text and wrapped chips for the gutter.
    std::unique_ptr<QWidget> content;
    if(m_fullWidthCoverSize.width()!=width) {
        content.reset(createCoverContent(std::max(40,width - 2 * Spacing::S)));
        m_fullWidthCoverSize=QSize(width,measureHeight(content.get(),width));
    }
    const bool needsScroll=m_fullWidthCoverSize.height()>maxHeight;
    const auto policy=needsScroll?Qt::ScrollBarAsNeeded:Qt::ScrollBarAlwaysOff;
    if(!content && m_coverInfo->verticalScrollBarPolicy()==policy) return;
    const int contentWidth=width-(needsScroll?8:0);
    if(needsScroll || !content)
        content.reset(createCoverContent(std::max(40,contentWidth - 2 * Spacing::S)));
    const int contentHeight=needsScroll?measureHeight(content.get(),contentWidth):m_fullWidthCoverSize.height();
    content->resize(contentWidth,contentHeight);
    m_coverInfo->setVerticalScrollBarPolicy(policy);
    m_coverInfo->setWidget(content.release());
}
void DvdShelfView::layoutOverlays()
{
    const auto front=!m_settingWorks && m_scene->isFullyExpanded()
        && (!m_code.isEmpty() || !m_title.isEmpty()) ? m_scene->selectedFrontRect() : std::nullopt;
    if(!front || front->width()<80
        || front->height()<80) {
        if(m_coverInfo) m_coverInfo->hide();
        if(m_coverActions) m_coverActions->hide();
        if(m_fanartContainer) m_fanartContainer->hide();
        m_previousWork->hide();
        m_nextWork->hide();
        return;
    }
    const auto offset=m_scene->renderWidget()->mapTo(this,QPoint());
    const QRectF cover=front->translated(offset);
    // Match the legacy overlay width and natural content height. Reserving a
    // scrollbar before it is needed forces extra text/chip rows.
    const QRectF availableCover=cover.intersected(QRectF(rect())).adjusted(8,0,-8,0);
    if (availableCover.width()<40 || availableCover.height()<1) {
        m_coverInfo->hide();
        m_coverActions->hide();
        m_fanartContainer->hide();
        m_previousWork->hide();
        m_nextWork->hide();
        return;
    }
    const int width=int(std::floor(std::min(availableCover.width(),std::clamp(m_scene->height()*0.55,240.0,600.0))));
    const int maxHeight=std::max(1,int(std::floor(availableCover.height())));
    updateCoverInfo(width,maxHeight);
    const int height=std::min(maxHeight,m_coverInfo->widget()->height());
    auto center=m_scene->selectedInfoAnchor().value_or(front->center())+QPointF(offset);
    center.setX(std::clamp(center.x(),availableCover.left()+width*0.5,availableCover.right()-width*0.5));
    center.setY(std::clamp(center.y(),availableCover.top()+height*0.5,availableCover.bottom()-height*0.5));
    m_coverInfo->setGeometry(qRound(center.x()-width*0.5),qRound(center.y()-height*0.5),width,height);
    if(m_coverInfo->isHidden()) { m_coverInfo->raise(); m_coverInfo->show(); }
    if(const auto spine=m_scene->selectedSpineCenter()) {
        m_coverActions->move(qRound(spine->x()+offset.x()-m_coverActions->width()*0.5),
                             qRound(spine->y()+offset.y()-m_coverActions->height()*0.5));
        if(m_coverActions->isHidden()) { m_coverActions->raise(); m_coverActions->show(); }
    }
    if(const auto disc=m_scene->selectedDiscCenter())
        set_fanart_strip_layout(disc->x()+offset.x()-width*0.5,
            disc->y()+offset.y()+m_scene->height()*0.41-124,width);
    layoutWorkNavigation(offset);
    if (m_overview->isVisible()) m_overview->raise();
}

void DvdShelfView::layoutWorkNavigation(const QPoint &offset)
{
    const auto bounds = m_scene->selectedCaseRect();
    const bool visible = bounds.has_value();
    if (visible) {
        const auto box = bounds->translated(offset);
        constexpr int gap = 10;
        constexpr int margin = 8;
        const int buttonSize = m_previousWork->width();
        const int right = std::max(margin, width() - margin - buttonSize);
        const int bottom = std::max(margin, height() - margin - buttonSize);
        const int y = std::clamp(qRound(box.center().y() - buttonSize * 0.5), margin, bottom);
        m_previousWork->move(std::clamp(qRound(box.left()) - gap - buttonSize, margin, right), y);
        m_nextWork->move(std::clamp(qRound(box.right()) + gap, margin, right), y);
        if(m_previousWork->isHidden()) m_previousWork->raise();
        if(m_nextWork->isHidden()) m_nextWork->raise();
    }
    m_previousWork->setVisible(visible);
    m_nextWork->setVisible(visible);
}

void DvdShelfView::refresh_expanded_work_meta(int virtualIndex)
{
    const qint64 workId = workIdAt(virtualIndex);
    if (!workId)
    {
        clearExpandedMeta();
        clearFanartOverlay();
        return;
    }
    QString error;
    SqliteConnection connection;
    if (!connection.open(m_database.databaseName(), true, &error)) return;
    const QString locale = settings::activeInterfaceLocale();
    const auto details = WorkRepository(connection.database()).findDetailsById(workId, &error, locale);
    if (!details.has_value()) { clearExpandedMeta(); return; }
    const WorkDetails &value = *details;
    m_title = value.work.titleForLocale(locale);
    if (m_title.isEmpty()) m_title = value.work.serialNumber;
    m_story = value.work.storyForLocale(locale);
    m_code = value.work.serialNumber;
    m_releaseDate = value.work.releaseDate;
    m_director = value.work.director;
    m_studio = value.makerName;
    m_label = value.labelName;
    m_series = value.seriesName;
    m_makerId = value.work.makerId.value_or(-1);
    m_labelId = value.work.labelId.value_or(-1);
    m_seriesId = value.work.seriesId.value_or(-1);
    m_hasLocalVideo = !value.work.videoUrl.trimmed().isEmpty();
    // Metadata refresh also follows video imports/removals without rebuilding
    // the shelf or losing the opened case and camera position.
    const auto sceneItems=m_scene->items();
    for(auto item:sceneItems) {
        if(item.stableId!=QString::number(workId)) continue;
        if(item.hasLocalVideo!=m_hasLocalVideo) {
            item.hasLocalVideo=m_hasLocalVideo;
            m_scene->updateItem(item);
        }
        break;
    }
    m_actresses.clear(); m_actors.clear(); m_tags.clear();
    for (const auto &person : value.actresses)
        m_actresses.append(QVariantMap{{"actress_id", person.id}, {"actress_name", person.name}});
    for (const auto &person : value.actors)
        m_actors.append(QVariantMap{{"actor_id", person.id}, {"actor_name", person.name}});
    for (const auto &tag : value.tags)
        m_tags.append(QVariantMap{{"tag_id", tag.id}, {"tag_name", tag.name},
                                  {"color", tag.color},
                                  {"text_color", readableTextColor(tag.color).name()}});
    emit expandedWorkMetaChanged();
    refresh_expanded_favorite_state(virtualIndex);

    QList<FanartEntry> fanartEntries;
    QString fanartError;
    if (m_fanartStrip != nullptr &&
        FanartStripWidget::parseJson(value.work.fanartJson, &fanartEntries, &fanartError))
    {
        const QString serial = value.work.serialNumber;
        FanartStripWidget::sortNumberedEntries(serial, fanartEntries);
        m_fanartStrip->setEntries(fanartEntries);
        m_fanartStrip->setDownloadCommit(serial,
            [this, workId, serial](int, const FanartEntry &previous,
                                   const FanartEntry &updated, QString *error) {
                return persistFanartPreview(workId, serial, previous, updated, error);
            });
    }
    else if (m_fanartStrip != nullptr)
    {
        m_fanartStrip->setEntries({});
    }
}

void DvdShelfView::refreshCurrentFavorite()
{
    const int index = selectedIndex();
    if (index >= 0)
        refresh_expanded_favorite_state(index);
}

void DvdShelfView::refresh_expanded_favorite_state(int virtualIndex)
{
    const qint64 workId = workIdAt(virtualIndex);
    QString error;
    SqliteConnection connection;
    const bool favorite = workId && m_privateDatabase.isValid()
        && connection.open(m_privateDatabase.databaseName(), true, &error)
        && PrivateRepository(connection.database()).isFavoriteWork(workId, &error);
    if (m_favorited != favorite) { m_favorited = favorite; emit expandedWorkFavoritedChanged(); }
}

void DvdShelfView::on_heart_clicked(int virtualIndex)
{
    const qint64 workId = workIdAt(virtualIndex);
    if (!workId || !m_privateDatabase.isValid()) return;
    QString error;
    SqliteConnection connection;
    if (!connection.open(m_privateDatabase.databaseName(), false, &error))
    {
        ToastNotification::showError(window(), QCoreApplication::translate("Darkeye", "收藏操作失败：%1").arg(error));
        return;
    }
    PrivateRepository privateRepository(connection.database());
    // Like Python, read the persisted state at click time: another page may
    // have changed it since this DVD was expanded.
    const bool favorite = privateRepository.isFavoriteWork(workId, &error);
    if (!error.isEmpty())
    {
        ToastNotification::showError(window(), QCoreApplication::translate("Darkeye", "收藏操作失败：%1").arg(error));
        return;
    }
    const bool changed = favorite
        ? privateRepository.removeFavoriteWork(workId, &error)
        : privateRepository.addFavoriteWork(workId, workAt(virtualIndex)->serialNumber, &error);
    if (!changed)
    {
        ToastNotification::showError(window(), QCoreApplication::translate("Darkeye", "收藏操作失败：%1").arg(error));
        return;
    }
    const bool nowFavorite = !favorite;
    if (m_favorited != nowFavorite)
    {
        m_favorited = nowFavorite;
        emit expandedWorkFavoritedChanged();
    }
    auto *favoriteButton = static_cast<CoverFavoriteButton *>(m_coverFavorite);
    if (nowFavorite) {
        favoriteButton->playSplash();
    } else {
        favoriteButton->cancelSplash();
    }
    emit favoriteChanged(workId, nowFavorite);
}

void DvdShelfView::on_cd_clicked(int virtualIndex)
{
    const qint64 workId = workIdAt(virtualIndex);
    if (!workId) return;
    QString error;
    SqliteConnection connection;
    if (!connection.open(m_database.databaseName(), true, &error)) return;
    const auto work = WorkRepository(connection.database()).findById(workId, &error);
    if (!work.has_value()) return;
    QStringList paths;
    for (const QString &raw : work->videoUrl.split(',', Qt::SkipEmptyParts))
    {
        const QString path = raw.trimmed();
        if (!path.isEmpty()) paths.append(path);
    }
    if (paths.isEmpty())
    {
        ToastNotification::showMessage(window(), QCoreApplication::translate("Darkeye", "没有可播放的视频"),
                                       ToastNotification::Level::Info, 2500);
        return;
    }
    const auto play = [this](const QString &path) {
        if (!utils::playVideo(path, settings::app().localVideoPlayer))
            ToastNotification::showMessage(window(), QCoreApplication::translate("Darkeye", "无法播放视频：%1").arg(path),
                                           ToastNotification::Level::Error, 3500);
    };
    if (paths.size() == 1)
    {
        play(paths.constFirst());
        return;
    }
    QMenu menu(this);
    for (const QString &path : std::as_const(paths))
    {
        QAction *action = menu.addAction(QFileInfo(path).fileName());
        action->setData(path);
    }
    if (QAction *selected = menu.exec(QCursor::pos())) play(selected->data().toString());
}

void DvdShelfView::on_edit_clicked(int virtualIndex)
{
    const qint64 workId = workIdAt(virtualIndex);
    if (workId) emit editRequested(workId);
}

void DvdShelfView::on_delete_clicked(int virtualIndex)
{
    const qint64 workId = workIdAt(virtualIndex);
    if (!workId || QMessageBox::question(this, QCoreApplication::translate("Darkeye", "确认删除"),
        QCoreApplication::translate("Darkeye", "确定要删除该作品吗？")) != QMessageBox::Yes) return;
    QString error;
    SqliteConnection connection;
    if (!connection.open(m_database.databaseName(), false, &error)) return;
    if (WorkRepository(connection.database()).setDeleted(workId, true, &error))
    {
        ToastNotification::showSuccess(window(), QCoreApplication::translate("Darkeye", "已标记删除"));
        emit workDeleted(workId);
    }
}

void DvdShelfView::copy_to_clipboard(const QString &text) const
{
    if (text.isEmpty() || !QApplication::clipboard()) return;
    QApplication::clipboard()->setText(text);
    ToastNotification::showSuccess(window(), QCoreApplication::translate("Darkeye", "番号已复制"), nullptr, 2000);
}

void DvdShelfView::on_actress_clicked(qint64 actressId)
{
    if (actressId > 0) emit actressRequested(actressId);
}

void DvdShelfView::on_actor_clicked(qint64 actorId)
{
    if (actorId > 0) emit actorRequested(actorId);
}

void DvdShelfView::on_tag_clicked(qint64 tagId)
{
    if (tagId > 0) emit tagRequested(tagId);
}

void DvdShelfView::on_director_clicked()
{
    if (!m_director.isEmpty()) emit directorRequested(m_director);
}

void DvdShelfView::on_studio_clicked()
{
    if (m_makerId > 0) emit makerRequested(m_makerId);
}

void DvdShelfView::on_label_clicked()
{
    if (m_labelId > 0) emit labelRequested(m_labelId);
}

void DvdShelfView::on_series_clicked()
{
    if (m_seriesId > 0) emit seriesRequested(m_seriesId);
}

void DvdShelfView::clearExpandedMeta()
{
    m_title.clear(); m_story.clear(); m_code.clear(); m_releaseDate.clear(); m_director.clear();
    m_studio.clear(); m_label.clear(); m_series.clear(); m_actresses.clear(); m_actors.clear(); m_tags.clear();
    m_makerId = m_labelId = m_seriesId = -1; m_hasLocalVideo = false; m_favorited = false;
    emit expandedWorkMetaChanged(); emit expandedWorkFavoritedChanged();
}

void DvdShelfView::clearFanartOverlay()
{
    if (m_fanartStrip != nullptr) m_fanartStrip->setEntries({});
    if (m_fanartContainer != nullptr) m_fanartContainer->hide();
}

qint64 DvdShelfView::currentWorkId() const { return m_scene->selectedId().toLongLong(); }

qint64 DvdShelfView::expandedWorkId() const
{
    return m_scene->isExpanded() ? currentWorkId() : 0;
}

QSet<qint64> DvdShelfView::displayedWorkIds() const
{
    QSet<qint64> ids;
    ids.reserve(m_works.size());
    for (const auto &work : m_works) ids.insert(work.id);
    return ids;
}

bool DvdShelfView::openWork(qint64 workId, bool expand)
{
    for (int i = 0; i < m_works.size(); ++i) {
        if (m_works[i].id != workId) continue;
        m_pendingHistoryIndex.reset();
        m_returnShelfOffset.reset();
        return focusWork(i, false, expand);
    }
    return false;
}

bool DvdShelfView::focusWork(int index, bool restoreShelfOffsetOnClose, bool expand)
{
    if (restoreShelfOffsetOnClose && !m_returnShelfOffset) m_returnShelfOffset = m_scene->shelfTargetOffset();
    m_useInitialShelfOffset=false;
    hideOverlays();
    m_scene->scrollToIndex(index);
    const QString id = QString::number(workIdAt(index));
    m_pendingOpen = expand ? id : QString();
    if(!m_scene->focusItem(id)) {
        m_pendingOpen.clear();
        if (m_returnShelfOffset) setShelfOffset(*m_returnShelfOffset);
        m_returnShelfOffset.reset();
        return false;
    }
    if(m_scene->state()==dvd_scene::DvdInteractionController::State::Focused) {
        m_pendingOpen.clear();
        if(m_scene->isExpanded() != expand) m_scene->toggleOpen();
    }
    updateSelection();
    return true;
}

void DvdShelfView::recordOpenedWork()
{
    const auto workId = expandedWorkId();
    if (workId <= 0) return;
    if (m_pendingHistoryIndex) {
        const auto index = *m_pendingHistoryIndex;
        m_pendingHistoryIndex.reset();
        if (m_workHistory[index] == workId) {
            m_historyIndex = index;
            return;
        }
    }
    if (m_workHistory.value(m_historyIndex) == workId) return;
    m_workHistory.resize(m_historyIndex + 1);
    m_workHistory.append(workId);
    m_historyIndex = m_workHistory.size() - 1;
}

std::optional<qsizetype> DvdShelfView::nextHistoryIndex(qsizetype from, int step) const
{
    const auto current = expandedWorkId();
    if (current <= 0) return std::nullopt;
    const auto &items = m_scene->items();
    for (auto index = from + step; index >= 0 && index < m_workHistory.size(); index += step) {
        const auto workId = m_workHistory[index];
        if (workId == current) continue;
        const auto id = QString::number(workId);
        if (std::any_of(items.cbegin(), items.cend(), [&id](const auto &item) { return item.stableId == id; })
            || findShelfWork(workId))
            return index;
    }
    return std::nullopt;
}

void DvdShelfView::updateWorkNavigation()
{
    const auto update = [this](QToolButton *button, int step) {
        const bool enabled = nextHistoryIndex(m_historyIndex, step).has_value();
        button->setEnabled(enabled);
        button->setCursor(enabled ? Qt::PointingHandCursor : Qt::ArrowCursor);
    };
    update(m_previousWork, -1);
    update(m_nextWork, 1);
}

void DvdShelfView::navigateWorkHistory(int step)
{
    for (auto index = nextHistoryIndex(m_historyIndex, step); index; index = nextHistoryIndex(*index, step)) {
        const int workIndex = ensureHistoryWork(m_workHistory[*index]);
        if (workIndex < 0) continue;
        m_pendingHistoryIndex = *index;
        if (focusWork(workIndex, true)) return;
        m_pendingHistoryIndex.reset();
    }
    updateWorkNavigation();
}

int DvdShelfView::ensureHistoryWork(qint64 workId)
{
    const int count = m_works.size() + m_temporaryWorks.size();
    for (int i = 0; i < count; ++i)
        if (workIdAt(i) == workId) return i;

    const auto work = findShelfWork(workId);
    if (!work) return -1;

    // History may cross filters. Add the target to the 3D scene only.
    auto items = m_scene->items();
    items.append(sceneItem(*work, count));
    if (!m_scene->setItems(std::move(items),false)) return -1;
    m_temporaryWorks.append(*work);
    return count;
}

std::optional<WorkSummary> DvdShelfView::findShelfWork(qint64 workId) const
{
    SqliteConnection connection;
    if (!connection.open(m_database.databaseName(), true)) return std::nullopt;
    WorkSearch search;
    search.restrictToIncludedWorkIds = true;
    search.includedWorkIds = {workId};
    const auto works = WorkRepository(connection.database()).search(search);
    if (works.isEmpty()) return std::nullopt;
    return works.first();
}

void DvdShelfView::clearTemporaryWorks()
{
    if (m_temporaryWorks.isEmpty()) return;
    auto items = m_scene->items();
    items.resize(m_works.size());
    m_temporaryWorks.clear();
    m_scene->setItems(std::move(items),false);
}

void DvdShelfView::hideOverlays()
{
    clearFanartOverlay();
}

void DvdShelfView::set_fanart_strip_layout(qreal left, qreal top, qreal width)
{
    if (m_fanartStrip == nullptr || m_fanartStrip->entries().isEmpty()) return;
    if(m_fanartContainer->isHidden()) { m_fanartContainer->raise(); m_fanartContainer->show(); }
    updateFanartGeometry(left, top, width);
}

void DvdShelfView::updateFanartGeometry(qreal left, qreal top, qreal width)
{
    if (m_fanartContainer == nullptr) return;
    constexpr int stripHeight = 124;
    int stripWidth = qMax(160, qRound(width));
    int stripLeft = qBound(0, qRound(left), qMax(0, this->width() - stripWidth));
    stripWidth = qMin(stripWidth, this->width() - stripLeft);
    const int stripTop = qBound(0, qRound(top), qMax(0, height() - stripHeight));
    m_fanartContainer->setGeometry(stripLeft, stripTop, stripWidth, stripHeight);
}

bool DvdShelfView::persistFanartPreview(qint64 workId, const QString &serial,
                                        const FanartEntry &previous, const FanartEntry &updated,
                                        QString *error)
{
    SqliteConnection connection;
    if (!connection.open(m_database.databaseName(), false, error))
        return false;
    WorkRepository repository(connection.database());
    if (!repository.updateFanartImage(workId, serial, previous.id, previous.url, previous.file,
                                      updated.url, updated.file, error))
        return false;

    if (!previous.file.isEmpty())
    {
        QString cleanupError;
        for (const QString &file : repository.unreferencedFanartFiles({previous.file}, &cleanupError))
        {
            const QString path = QDir(m_fanartDirectory).filePath(file);
            if (QFileInfo::exists(path) && !QFile::remove(path))
                cleanupError = QCoreApplication::translate("Darkeye", "无法删除剧照：%1").arg(path);
        }
        if (!cleanupError.isEmpty())
            Toast::showWarning(window(), cleanupError);
    }
    return true;
}

void DvdShelfView::positionOverview()
{
    constexpr int inset = 2;
    constexpr int coverGap = Spacing::CoverColumnGap;
    const QRect area = contentsRect();
    const int width = qMin(m_overview->sizeHint().width(), qMax(0, area.width() - 2 * inset));
    const int y = qMax(area.top(), area.bottom() + 1 - inset - m_overview->height());
    m_overview->setGeometry(area.x() + (area.width() - width) / 2, y, width, m_overview->height());
    m_scene->setFocusBottomInset(m_overview->isHidden() ? 0 : area.bottom() + 1 - y + coverGap);
}

void DvdShelfView::hideEvent(QHideEvent *event)
{
    m_scene->purgeCoverCache();
    QWidget::hideEvent(event);
}

void DvdShelfView::resizeEvent(QResizeEvent *event)
{
    QWidget::resizeEvent(event);
    positionOverview();
    updateInitialShelfOffset();
    layoutOverlays();
}

void DvdShelfView::showContextMenu(const QPoint &position)
{
    if(currentWorkId()>0) {
        refresh_expanded_favorite_state(selectedIndex());
        m_contextMenu->exec(position);
    } else {
        QMenu menu(this);
        menu.addAction(m_scene->renderWidget()->statisticsAction());
        menu.exec(position);
    }
}

void DvdShelfView::scrollByStep(int direction)
{
    auto *bar = m_coverInfo->verticalScrollBar();
    if (m_coverInfo->isVisible() && bar->minimum() < bar->maximum()) {
        bar->setValue(bar->value() + direction * 3 * bar->singleStep());
        return;
    }
    m_useInitialShelfOffset = false;
    m_scene->scrollShelf(direction);
}

bool DvdShelfView::eventFilter(QObject *object,QEvent *event)
{
    if (event->type() == QEvent::KeyPress
        && (object == m_scene->renderWidget() || object == m_previousWork || object == m_nextWork)
        && m_scene->isExpanded()) {
        const auto *key = static_cast<QKeyEvent *>(event);
        if (!(key->modifiers() & ~Qt::KeypadModifier)
            && (key->key() == Qt::Key_Up || key->key() == Qt::Key_Down)) {
            m_useInitialShelfOffset = false;
            if (!key->isAutoRepeat()) navigateWorkHistory(key->key() == Qt::Key_Up ? -1 : 1);
            return true;
        }
    }
    const bool onCoverViewport=m_coverInfo && object==m_coverInfo->viewport();
    if(onCoverViewport && event->type()==QEvent::Wheel) {
        const auto *bar=m_coverInfo->verticalScrollBar();
        if(bar->minimum()==bar->maximum()) {
            auto *wheel=static_cast<QWheelEvent *>(event);
            if(!wheel->angleDelta().isNull() || !wheel->pixelDelta().isNull()) {
                auto *canvas=m_scene->renderWidget();
                QWheelEvent forwarded(canvas->mapFromGlobal(wheel->globalPosition()),
                    wheel->globalPosition(),wheel->pixelDelta(),wheel->angleDelta(),
                    wheel->buttons(),wheel->modifiers(),wheel->phase(),wheel->inverted(),
                    wheel->source(),wheel->pointingDevice());
                QApplication::sendEvent(canvas,&forwarded);
            }
            wheel->accept();
            return true;
        }
    }
    if(onCoverViewport && event->type()==QEvent::ContextMenu
        && static_cast<QContextMenuEvent *>(event)->reason()==QContextMenuEvent::Mouse) {
        // The scene decides on right-button release whether to open its menu.
        return true;
    }
    if(onCoverViewport
        && (event->type()==QEvent::MouseButtonPress || event->type()==QEvent::MouseButtonRelease
            || event->type()==QEvent::MouseMove)) {
        const auto *mouse=static_cast<QMouseEvent *>(event);
        const auto sceneButtons=Qt::LeftButton | Qt::RightButton | Qt::MiddleButton;
        if((mouse->button() | mouse->buttons()) & sceneButtons) {
            auto *canvas=m_scene->renderWidget();
            QMouseEvent forwarded(event->type(),canvas->mapFromGlobal(mouse->globalPosition()),
                mouse->globalPosition(),mouse->button(),mouse->buttons(),mouse->modifiers());
            return QApplication::sendEvent(canvas,&forwarded);
        }
    }
    if(object==m_scene->renderWidget()) {
        if(event->type()==QEvent::MouseButtonPress) {
            const auto *mouse=static_cast<QMouseEvent *>(event);
            if(mouse->button()==Qt::RightButton) { m_rightPress=mouse->position(); m_rightDragged=false; }
        }
        if(event->type()==QEvent::MouseMove) {
            const auto *mouse=static_cast<QMouseEvent *>(event);
            if(mouse->buttons().testFlag(Qt::RightButton)
                && (mouse->position()-m_rightPress).manhattanLength()>QApplication::startDragDistance()) m_rightDragged=true;
        }
        if(event->type()==QEvent::MouseButtonRelease) {
            const auto *mouse=static_cast<QMouseEvent *>(event);
            if(mouse->button()==Qt::RightButton
                && !m_rightDragged
                && (mouse->position()-m_rightPress).manhattanLength()<=QApplication::startDragDistance()) {
                const QPoint position=mouse->globalPosition().toPoint();
                // Let the scene finish its release handling before opening a modal menu.
                QTimer::singleShot(0,this,[this,position] { showContextMenu(position); });
            }
        }
        if(event->type()==QEvent::ContextMenu) {
            const auto *context=static_cast<QContextMenuEvent *>(event);
            // macOS can send mouse context menus on press. Wait until release
            // so a drag does not open the menu.
            if(context->reason()==QContextMenuEvent::Keyboard)
                showContextMenu(context->globalPos());
            return true;
        }
        if(event->type()==QEvent::Wheel || event->type()==QEvent::MouseButtonPress
            || event->type()==QEvent::KeyPress) m_useInitialShelfOffset=false;
        if(event->type()==QEvent::Resize) {
            QTimer::singleShot(0,this,[this] { updateInitialShelfOffset(); layoutOverlays(); });
        }
    }
    return QWidget::eventFilter(object,event);
}

} // namespace darkeye
